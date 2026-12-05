/* SPDX-FileCopyrightText: Reader fork contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The libretro host's Vulkan side (vulkan_host.h says what it does).
 */

#if defined(READER_LIBRETRO_VULKAN)

// The emulator's own Vulkan code may ask for no prototypes; this file calls the system's library.
#undef VK_NO_PROTOTYPES
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR 1
#endif
#include <android/native_window.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "libretro.h"
#include "libretro_vulkan.h"
#include "libretro_core.h"
#include "vulkan_host.h"

namespace ReaderLibretro::VulkanHost {

namespace {

constexpr uint64_t kWaitNs = 2'000'000'000ull; ///< For the device to finish a picture; far more than it takes

void Say(uint32_t level, const std::string& message) {
    Log(level, "libretro (Vulkan): " + message);
}

/// A window of the app's and what is drawn into it.
struct Target {
    ANativeWindow* window = nullptr; ///< Held (ANativeWindow_acquire) for as long as it is followed
    int window_width = 0, window_height = 0; ///< The window's size when the swapchain was made
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    std::vector<VkImage> images;
    VkExtent2D extent{};
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence done = VK_NULL_HANDLE; ///< The last picture drawn into it has left the device
    VkSemaphore acquired = VK_NULL_HANDLE, drawn = VK_NULL_HANDLE;
    bool stale = false;  ///< The swapchain no longer fits its Surface: made again before the next picture
    unsigned looked = 0; ///< Counts FollowWindow's calls: the Surface's size is asked for now and then
    bool failed = false; ///< Nothing can be drawn on this Surface: left alone until another comes
};

/// A picture read back: an image to draw into and a buffer the program's memory can see.
struct ReadBack {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory buffer_memory = VK_NULL_HANDLE;
    int width = 0, height = 0;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence done = VK_NULL_HANDLE;
};

VkInstance g_instance = VK_NULL_HANDLE;
VkPhysicalDevice g_gpu = VK_NULL_HANDLE;
VkDevice g_device = VK_NULL_HANDLE;
VkQueue g_queue = VK_NULL_HANDLE, g_present_queue = VK_NULL_HANDLE;
uint32_t g_family = 0, g_present_family = 0;
const retro_hw_render_context_negotiation_interface_vulkan* g_negotiation = nullptr;
VkCommandPool g_pool = VK_NULL_HANDLE;
Target g_targets[2];
ReadBack g_read;
retro_hw_render_interface_vulkan g_interface{};
bool g_started = false;
/// The queue is one thread's at a time: the core submits from threads of its own (lock_queue).
std::mutex g_queue_mutex;

/// The core's finished picture (set_image), and what must have happened before it is read.
VkImage g_picture = VK_NULL_HANDLE;
VkImageLayout g_picture_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
std::vector<VkSemaphore> g_picture_waits;
uint32_t g_sync = 0;

// ---- Small things ----

bool Wait(VkFence fence) {
    return fence == VK_NULL_HANDLE || vkWaitForFences(g_device, 1, &fence, VK_TRUE, kWaitNs) == VK_SUCCESS;
}

VkFence MakeFence() {
    VkFenceCreateInfo info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkFence fence = VK_NULL_HANDLE;
    vkCreateFence(g_device, &info, nullptr, &fence);
    return fence;
}

VkSemaphore MakeSemaphore() {
    VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore semaphore = VK_NULL_HANDLE;
    vkCreateSemaphore(g_device, &info, nullptr, &semaphore);
    return semaphore;
}

/// After a picture that did not leave for the device: its fence and semaphores are in no known
/// state, so new ones take their place.
void Renew(Target& target) {
    {
        std::scoped_lock lock{g_queue_mutex};
        vkDeviceWaitIdle(g_device);
    }
    vkDestroyFence(g_device, target.done, nullptr);
    vkDestroySemaphore(g_device, target.acquired, nullptr);
    vkDestroySemaphore(g_device, target.drawn, nullptr);
    target.done = MakeFence();
    target.acquired = MakeSemaphore();
    target.drawn = MakeSemaphore();
    target.stale = true;
}

void Barrier(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
             VkAccessFlags to_access, VkPipelineStageFlags from_stage, VkPipelineStageFlags to_stage) {
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = from_access;
    barrier.dstAccessMask = to_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commands, from_stage, to_stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

/// Black, and over it the part of the core's picture, in an image `width` by `height` that is
/// ready to be copied into (TRANSFER_DST_OPTIMAL). Whether the core's picture was read.
bool Draw(VkCommandBuffer commands, VkImage image, int width, int height, const float part[4], const Area& to,
          int frame_width, int frame_height) {
    const VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};
    const VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &whole);
    // What of `to` is inside the image; a blit may not reach outside it.
    const int left = std::clamp(to.x, 0, width), right = std::clamp(to.x + to.width, 0, width);
    const int top = std::clamp(to.y, 0, height), bottom = std::clamp(to.y + to.height, 0, height);
    if (g_picture == VK_NULL_HANDLE || frame_width <= 0 || frame_height <= 0 || right <= left || bottom <= top) {
        return false;
    }
    const auto across = [frame_width](float fraction) {
        return std::clamp(static_cast<int>(fraction * frame_width + 0.5f), 0, frame_width);
    };
    const auto down = [frame_height](float fraction) {
        return std::clamp(static_cast<int>(fraction * frame_height + 0.5f), 0, frame_height);
    };
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[0] = {across(part[0]), down(part[1]), 0};
    blit.srcOffsets[1] = {across(part[0] + part[2]), down(part[1] + part[3]), 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[0] = {left, top, 0};
    blit.dstOffsets[1] = {right, bottom, 1};
    if (blit.srcOffsets[1].x <= blit.srcOffsets[0].x || blit.srcOffsets[1].y <= blit.srcOffsets[0].y) {
        return false;
    }
    // The core's picture is lent for reading: it goes back as it came.
    Barrier(commands, g_picture, g_picture_layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdBlitImage(commands, g_picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &blit, VK_FILTER_LINEAR);
    Barrier(commands, g_picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g_picture_layout, VK_ACCESS_TRANSFER_READ_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    return true;
}

/// The commands to the device: after `wait` (a swapchain's image is there) and, where the core's
/// picture was read, after what the core said it waits for.
bool Submit(VkCommandBuffer commands, VkFence fence, VkSemaphore wait, VkSemaphore signal, bool read_picture) {
    std::vector<VkSemaphore> waits;
    if (wait != VK_NULL_HANDLE) {
        waits.push_back(wait);
    }
    if (read_picture) {
        waits.insert(waits.end(), g_picture_waits.begin(), g_picture_waits.end());
        g_picture_waits.clear(); // a semaphore is waited for once
    }
    const std::vector<VkPipelineStageFlags> stages(waits.size(), VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = static_cast<uint32_t>(waits.size());
    submit.pWaitSemaphores = waits.data();
    submit.pWaitDstStageMask = stages.data();
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    submit.signalSemaphoreCount = signal != VK_NULL_HANDLE ? 1 : 0;
    submit.pSignalSemaphores = &signal;
    std::scoped_lock lock{g_queue_mutex};
    return vkQueueSubmit(g_queue, 1, &submit, fence) == VK_SUCCESS;
}

bool Begin(VkCommandBuffer commands) {
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return vkResetCommandBuffer(commands, 0) == VK_SUCCESS && vkBeginCommandBuffer(commands, &begin) == VK_SUCCESS;
}

// ---- A window's surface and swapchain ----

void DropSwapchain(Target& target) {
    if (target.swapchain != VK_NULL_HANDLE) {
        Wait(target.done);
        vkDestroySwapchainKHR(g_device, target.swapchain, nullptr);
        target.swapchain = VK_NULL_HANDLE;
    }
    target.images.clear();
    target.extent = {};
}

void DropSurface(Target& target) {
    DropSwapchain(target);
    if (target.surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(g_instance, target.surface, nullptr);
        target.surface = VK_NULL_HANDLE;
    }
}

bool MakeSurface(Target& target) {
    VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    info.window = target.window;
    return vkCreateAndroidSurfaceKHR(g_instance, &info, nullptr, &target.surface) == VK_SUCCESS;
}

/// A swapchain of the Surface's size, in the place of the one before. The picture is handed over
/// upright (no pre-rotation): where the screen is turned, Android turns it.
bool MakeSwapchain(Target& target) {
    VkBool32 shown = VK_FALSE;
    if (vkGetPhysicalDeviceSurfaceSupportKHR(g_gpu, g_present_family, target.surface, &shown) != VK_SUCCESS || !shown) {
        return false;
    }
    VkSurfaceCapabilitiesKHR capabilities{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_gpu, target.surface, &capabilities) != VK_SUCCESS) {
        return false;
    }
    const int window_width = ANativeWindow_getWidth(target.window), window_height = ANativeWindow_getHeight(target.window);
    VkExtent2D extent = capabilities.currentExtent;
    if (extent.width == UINT32_MAX || extent.width == 0 || extent.height == 0) {
        extent = {static_cast<uint32_t>(std::max(window_width, 0)), static_cast<uint32_t>(std::max(window_height, 0))};
    }
    if (extent.width == 0 || extent.height == 0 ||
        (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) == 0) {
        return false;
    }
    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_gpu, target.surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(g_gpu, target.surface, &count, formats.data());
    formats.resize(count);
    if (formats.empty()) {
        return false;
    }
    VkSurfaceFormatKHR format = formats[0];
    for (const VkFormat wanted : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}) { // the last found wins
        for (const VkSurfaceFormatKHR& offered : formats) {
            if (offered.format == wanted && offered.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                format = offered;
            }
        }
    }
    // The game's thread keeps the pace itself: a picture is shown at once, never waited for,
    // where the device has that.
    count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(g_gpu, target.surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(g_gpu, target.surface, &count, modes.data());
    modes.resize(count);
    const bool mailbox = std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end();

    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = target.surface;
    info.minImageCount = std::max(capabilities.minImageCount + 1, 3u);
    if (capabilities.maxImageCount != 0) {
        info.minImageCount = std::min(info.minImageCount, capabilities.maxImageCount);
    }
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = (capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0
                            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                            : capabilities.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    for (const VkCompositeAlphaFlagBitsKHR wanted : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR}) {
        if ((capabilities.supportedCompositeAlpha & wanted) != 0) {
            info.compositeAlpha = wanted; // opaque where the device has it
        }
    }
    info.presentMode = mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    info.oldSwapchain = target.swapchain;
    Wait(target.done);
    VkSwapchainKHR made = VK_NULL_HANDLE;
    const VkResult result = vkCreateSwapchainKHR(g_device, &info, nullptr, &made);
    if (target.swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(g_device, target.swapchain, nullptr);
        target.swapchain = VK_NULL_HANDLE;
    }
    target.images.clear();
    if (result != VK_SUCCESS) {
        return false;
    }
    target.swapchain = made;
    count = 0;
    vkGetSwapchainImagesKHR(g_device, made, &count, nullptr);
    target.images.resize(count);
    vkGetSwapchainImagesKHR(g_device, made, &count, target.images.data());
    target.images.resize(count);
    target.extent = extent;
    target.window_width = window_width;
    target.window_height = window_height;
    target.stale = false;
    return !target.images.empty();
}

/// The surface and the swapchain of the target's window, from nothing.
bool MakeWindow(Target& target) {
    DropSurface(target);
    return MakeSurface(target) && MakeSwapchain(target);
}

// ---- What the core calls (retro_hw_render_interface_vulkan) ----

void SetImage(void*, const retro_vulkan_image* image, uint32_t semaphore_count, const VkSemaphore* semaphores, uint32_t) {
    g_picture_waits.clear();
    if (image == nullptr) {
        g_picture = VK_NULL_HANDLE;
        return;
    }
    g_picture = image->create_info.image;
    g_picture_layout = image->image_layout;
    if (semaphores != nullptr) {
        g_picture_waits.assign(semaphores, semaphores + semaphore_count);
    }
}

uint32_t SyncIndex(void*) {
    return g_sync;
}

uint32_t SyncIndexMask(void*) {
    return 0b11;
}

/// The core is about to draw its next picture, perhaps into another image: what was copied from
/// the last one has left the device by then.
void WaitSyncIndex(void*) {
    for (Target& target : g_targets) {
        Wait(target.done);
    }
    Wait(g_read.done);
}

void SetCommandBuffers(void*, uint32_t count, const VkCommandBuffer*) {
    // Not run here: a core that leaves its commands to the frontend would show nothing.
    static bool said = false;
    if (count > 0 && !said) {
        said = true;
        Say(READER_CORE_LOG_ERROR, "the core hands its command buffers over, which this host does not run");
    }
}

void LockQueue(void*) {
    g_queue_mutex.lock();
}

void UnlockQueue(void*) {
    g_queue_mutex.unlock();
}

void SetSignalSemaphore(void*, VkSemaphore) {}

// ---- A picture read back ----

uint32_t MemoryType(uint32_t allowed, VkMemoryPropertyFlags wanted) {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(g_gpu, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if ((allowed & (1u << i)) != 0 && (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
            return i;
        }
    }
    return UINT32_MAX;
}

void DropReadBack() {
    Wait(g_read.done);
    if (g_read.image != VK_NULL_HANDLE) {
        vkDestroyImage(g_device, g_read.image, nullptr);
    }
    if (g_read.buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(g_device, g_read.buffer, nullptr);
    }
    if (g_read.image_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_read.image_memory, nullptr);
    }
    if (g_read.buffer_memory != VK_NULL_HANDLE) {
        vkFreeMemory(g_device, g_read.buffer_memory, nullptr);
    }
    g_read.image = VK_NULL_HANDLE;
    g_read.buffer = VK_NULL_HANDLE;
    g_read.image_memory = g_read.buffer_memory = VK_NULL_HANDLE;
    g_read.width = g_read.height = 0;
}

bool ReadBackReady(int width, int height) {
    if (g_read.image != VK_NULL_HANDLE && g_read.width == width && g_read.height == height) {
        return true;
    }
    DropReadBack();
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R8G8B8A8_UNORM;
    image.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer.size = static_cast<VkDeviceSize>(width) * height * 4;
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(g_device, &image, nullptr, &g_read.image) != VK_SUCCESS ||
        vkCreateBuffer(g_device, &buffer, nullptr, &g_read.buffer) != VK_SUCCESS) {
        DropReadBack();
        return false;
    }
    VkMemoryRequirements image_needs{}, buffer_needs{};
    vkGetImageMemoryRequirements(g_device, g_read.image, &image_needs);
    vkGetBufferMemoryRequirements(g_device, g_read.buffer, &buffer_needs);
    VkMemoryAllocateInfo image_memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    image_memory.allocationSize = image_needs.size;
    image_memory.memoryTypeIndex = MemoryType(image_needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (image_memory.memoryTypeIndex == UINT32_MAX) {
        image_memory.memoryTypeIndex = MemoryType(image_needs.memoryTypeBits, 0);
    }
    VkMemoryAllocateInfo buffer_memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    buffer_memory.allocationSize = buffer_needs.size;
    buffer_memory.memoryTypeIndex = MemoryType(buffer_needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                                                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (image_memory.memoryTypeIndex == UINT32_MAX || buffer_memory.memoryTypeIndex == UINT32_MAX ||
        vkAllocateMemory(g_device, &image_memory, nullptr, &g_read.image_memory) != VK_SUCCESS ||
        vkAllocateMemory(g_device, &buffer_memory, nullptr, &g_read.buffer_memory) != VK_SUCCESS ||
        vkBindImageMemory(g_device, g_read.image, g_read.image_memory, 0) != VK_SUCCESS ||
        vkBindBufferMemory(g_device, g_read.buffer, g_read.buffer_memory, 0) != VK_SUCCESS) {
        DropReadBack();
        return false;
    }
    g_read.width = width;
    g_read.height = height;
    return true;
}

/// A device of the host's own, for a core that negotiates none.
bool MakeDevice(retro_vulkan_context& context, VkSurfaceKHR surface) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(g_gpu, &count, families.data());
    uint32_t family = UINT32_MAX;
    for (uint32_t i = 0; i < count && family == UINT32_MAX; ++i) {
        VkBool32 shown = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(g_gpu, i, surface, &shown);
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 && shown) {
            family = i;
        }
    }
    if (family == UINT32_MAX) {
        return false;
    }
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    const char* const extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = extensions;
    if (vkCreateDevice(g_gpu, &info, nullptr, &context.device) != VK_SUCCESS) {
        return false;
    }
    context.gpu = g_gpu;
    vkGetDeviceQueue(context.device, family, 0, &context.queue);
    context.queue_family_index = family;
    context.presentation_queue = context.queue;
    context.presentation_queue_family_index = family;
    return true;
}

} // namespace

bool Start(const void* negotiation, void* window) {
    g_negotiation = static_cast<const retro_hw_render_context_negotiation_interface_vulkan*>(negotiation);
    if (g_negotiation != nullptr && g_negotiation->interface_type != RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN) {
        g_negotiation = nullptr;
    }
    if (window == nullptr) {
        return false;
    }
    VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    application.pApplicationName = "Furoshiki";
    application.pEngineName = "Furoshiki";
    application.apiVersion = VK_API_VERSION_1_1;
    const VkApplicationInfo* given = g_negotiation != nullptr && g_negotiation->get_application_info != nullptr
                                         ? g_negotiation->get_application_info()
                                         : nullptr;
    const char* const instance_extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
    VkInstanceCreateInfo instance{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instance.pApplicationInfo = given != nullptr ? given : &application;
    instance.enabledExtensionCount = 2;
    instance.ppEnabledExtensionNames = instance_extensions;
    if (vkCreateInstance(&instance, nullptr, &g_instance) != VK_SUCCESS) {
        Say(READER_CORE_LOG_ERROR, "no Vulkan instance could be made on this device");
        return false;
    }
    uint32_t count = 1;
    const VkResult listed = vkEnumeratePhysicalDevices(g_instance, &count, &g_gpu);
    if ((listed != VK_SUCCESS && listed != VK_INCOMPLETE) || count == 0 || g_gpu == VK_NULL_HANDLE) {
        Say(READER_CORE_LOG_ERROR, "this device offers no graphics processor to Vulkan");
        return false;
    }
    Target& first = g_targets[0];
    first.window = static_cast<ANativeWindow*>(window);
    ANativeWindow_acquire(first.window);
    if (!MakeSurface(first)) {
        Say(READER_CORE_LOG_ERROR, "the app's Surface takes no Vulkan surface");
        return false;
    }
    retro_vulkan_context context{};
    const char* device_extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    const VkPhysicalDeviceFeatures features{};
    const bool made = g_negotiation != nullptr && g_negotiation->create_device != nullptr
                          ? g_negotiation->create_device(&context, g_instance, g_gpu, first.surface, &vkGetInstanceProcAddr,
                                                         device_extensions, 1, nullptr, 0, &features)
                          : MakeDevice(context, first.surface);
    if (!made || context.device == VK_NULL_HANDLE || context.queue == VK_NULL_HANDLE) {
        Say(READER_CORE_LOG_ERROR, "no Vulkan device could be made");
        return false;
    }
    g_gpu = context.gpu != VK_NULL_HANDLE ? context.gpu : g_gpu;
    g_device = context.device;
    g_queue = context.queue;
    g_family = context.queue_family_index;
    g_present_queue = context.presentation_queue != VK_NULL_HANDLE ? context.presentation_queue : context.queue;
    g_present_family = context.presentation_queue != VK_NULL_HANDLE ? context.presentation_queue_family_index : g_family;

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = g_family;
    VkCommandBuffer buffers[3]{};
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 3;
    if (vkCreateCommandPool(g_device, &pool, nullptr, &g_pool) != VK_SUCCESS) {
        Say(READER_CORE_LOG_ERROR, "no command pool could be made");
        return false;
    }
    allocate.commandPool = g_pool;
    if (vkAllocateCommandBuffers(g_device, &allocate, buffers) != VK_SUCCESS) {
        Say(READER_CORE_LOG_ERROR, "no command buffers could be made");
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        g_targets[i].commands = buffers[i];
        g_targets[i].done = MakeFence();
        g_targets[i].acquired = MakeSemaphore();
        g_targets[i].drawn = MakeSemaphore();
    }
    g_read.commands = buffers[2];
    g_read.done = MakeFence();

    g_interface = {};
    g_interface.interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN;
    g_interface.interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION;
    g_interface.handle = &g_interface;
    g_interface.instance = g_instance;
    g_interface.gpu = g_gpu;
    g_interface.device = g_device;
    g_interface.get_device_proc_addr = &vkGetDeviceProcAddr;
    g_interface.get_instance_proc_addr = &vkGetInstanceProcAddr;
    g_interface.queue = g_queue;
    g_interface.queue_index = g_family;
    g_interface.set_image = &SetImage;
    g_interface.get_sync_index = &SyncIndex;
    g_interface.get_sync_index_mask = &SyncIndexMask;
    g_interface.set_command_buffers = &SetCommandBuffers;
    g_interface.wait_sync_index = &WaitSyncIndex;
    g_interface.lock_queue = &LockQueue;
    g_interface.unlock_queue = &UnlockQueue;
    g_interface.set_signal_semaphore = &SetSignalSemaphore;
    g_started = true;

    if (!MakeSwapchain(first)) {
        Say(READER_CORE_LOG_ERROR, "no swapchain could be made on the app's Surface");
        return false;
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(g_gpu, &properties);
    Say(READER_CORE_LOG_INFO, std::string("drawing with ") + properties.deviceName + ", Vulkan " +
                                  std::to_string(VK_VERSION_MAJOR(properties.apiVersion)) + "." +
                                  std::to_string(VK_VERSION_MINOR(properties.apiVersion)) + "." +
                                  std::to_string(VK_VERSION_PATCH(properties.apiVersion)) + ", driver " +
                                  std::to_string(properties.driverVersion));
    return true;
}

const void* Interface() {
    return g_started ? &g_interface : nullptr;
}

void FollowWindow(int which, void* window) {
    if (!g_started || which < 0 || which > 1) {
        return;
    }
    Target& target = g_targets[which];
    auto* now = static_cast<ANativeWindow*>(window);
    if (now != target.window) {
        DropSurface(target);
        if (target.window != nullptr) {
            ANativeWindow_release(target.window);
        }
        target.window = now;
        target.failed = false;
        target.stale = false;
        if (now == nullptr) {
            return;
        }
        ANativeWindow_acquire(now);
        if (!MakeWindow(target)) {
            target.failed = true;
            Say(READER_CORE_LOG_ERROR, which == 0 ? "the new Surface cannot be drawn on" : "the second Surface cannot be drawn on");
        }
        return;
    }
    if (now == nullptr || target.failed) {
        return;
    }
    bool resized = ANativeWindow_getWidth(now) != target.window_width || ANativeWindow_getHeight(now) != target.window_height;
    // A window that has a swapchain may go on saying the swapchain's size: about once a second
    // the Surface itself is asked.
    if (!resized && target.swapchain != VK_NULL_HANDLE && ++target.looked % 60 == 0) {
        VkSurfaceCapabilitiesKHR capabilities{};
        const VkResult asked = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_gpu, target.surface, &capabilities);
        if (asked == VK_ERROR_SURFACE_LOST_KHR) {
            target.stale = true;
        } else if (asked == VK_SUCCESS && capabilities.currentExtent.width != UINT32_MAX &&
                   capabilities.currentExtent.width != 0 && capabilities.currentExtent.height != 0) {
            resized = capabilities.currentExtent.width != target.extent.width ||
                      capabilities.currentExtent.height != target.extent.height;
        }
    }
    if ((target.stale || resized || target.swapchain == VK_NULL_HANDLE) && !MakeSwapchain(target) && !MakeWindow(target)) {
        target.failed = true;
        Say(READER_CORE_LOG_ERROR, "the Surface's swapchain could not be made again");
    }
}

bool WindowSize(int which, int& width, int& height) {
    if (!g_started || which < 0 || which > 1 || g_targets[which].swapchain == VK_NULL_HANDLE) {
        return false;
    }
    width = static_cast<int>(g_targets[which].extent.width);
    height = static_cast<int>(g_targets[which].extent.height);
    return true;
}

void Show(int which, const float part[4], const Area& to, int frame_width, int frame_height) {
    if (!g_started || which < 0 || which > 1) {
        return;
    }
    Target& target = g_targets[which];
    if (which == 0) {
        g_sync = (g_sync + 1) & 1u;
    }
    if (target.swapchain == VK_NULL_HANDLE || target.stale || !Wait(target.done)) {
        return;
    }
    uint32_t index = 0;
    // No time limit: Android's swapchains took none for years, and with the mode chosen an image is free.
    const VkResult got = vkAcquireNextImageKHR(g_device, target.swapchain, UINT64_MAX, target.acquired, VK_NULL_HANDLE, &index);
    if (got == VK_ERROR_OUT_OF_DATE_KHR || got == VK_ERROR_SURFACE_LOST_KHR) {
        target.stale = true;
        return;
    }
    if ((got != VK_SUCCESS && got != VK_SUBOPTIMAL_KHR) || index >= target.images.size()) {
        return; // no image to draw into: this picture is not shown
    }
    const VkImage image = target.images[index];
    bool sent = false;
    if (Begin(target.commands)) {
        Barrier(target.commands, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        const bool read = Draw(target.commands, image, static_cast<int>(target.extent.width),
                               static_cast<int>(target.extent.height), part, to, frame_width, frame_height);
        Barrier(target.commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                VK_ACCESS_TRANSFER_WRITE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        if (vkEndCommandBuffer(target.commands) == VK_SUCCESS) {
            vkResetFences(g_device, 1, &target.done);
            sent = Submit(target.commands, target.done, target.acquired, target.drawn, read);
        }
    }
    if (!sent) {
        Renew(target);
        return;
    }
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &target.drawn;
    present.swapchainCount = 1;
    present.pSwapchains = &target.swapchain;
    present.pImageIndices = &index;
    VkResult shown;
    {
        std::scoped_lock lock{g_queue_mutex};
        shown = vkQueuePresentKHR(g_present_queue, &present);
    }
    if (shown == VK_ERROR_OUT_OF_DATE_KHR || shown == VK_ERROR_SURFACE_LOST_KHR) {
        target.stale = true;
    }
}

bool Read(const float part[4], const Area& to, int frame_width, int frame_height, int width, int height,
          std::vector<uint8_t>& pixels) {
    pixels.clear();
    if (!g_started || width <= 0 || height <= 0 || width > 16384 || height > 16384 || !ReadBackReady(width, height) ||
        !Wait(g_read.done) || !Begin(g_read.commands)) {
        return false;
    }
    Barrier(g_read.commands, g_read.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    const bool read = Draw(g_read.commands, g_read.image, width, height, part, to, frame_width, frame_height);
    Barrier(g_read.commands, g_read.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    vkCmdCopyImageToBuffer(g_read.commands, g_read.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g_read.buffer, 1, &copy);
    if (vkEndCommandBuffer(g_read.commands) != VK_SUCCESS) {
        return false;
    }
    vkResetFences(g_device, 1, &g_read.done);
    if (!Submit(g_read.commands, g_read.done, VK_NULL_HANDLE, VK_NULL_HANDLE, read)) {
        vkDestroyFence(g_device, g_read.done, nullptr);
        g_read.done = MakeFence();
        return false;
    }
    void* mapped = nullptr;
    const std::size_t size = static_cast<std::size_t>(width) * height * 4;
    if (!Wait(g_read.done) || vkMapMemory(g_device, g_read.buffer_memory, 0, size, 0, &mapped) != VK_SUCCESS) {
        return false;
    }
    pixels.resize(size);
    std::memcpy(pixels.data(), mapped, size);
    vkUnmapMemory(g_device, g_read.buffer_memory);
    return true;
}

void Stop() {
    if (g_device != VK_NULL_HANDLE) {
        {
            std::scoped_lock lock{g_queue_mutex};
            vkDeviceWaitIdle(g_device);
        }
        DropReadBack();
        if (g_read.done != VK_NULL_HANDLE) {
            vkDestroyFence(g_device, g_read.done, nullptr);
        }
        for (Target& target : g_targets) {
            DropSwapchain(target);
            if (target.done != VK_NULL_HANDLE) {
                vkDestroyFence(g_device, target.done, nullptr);
            }
            if (target.acquired != VK_NULL_HANDLE) {
                vkDestroySemaphore(g_device, target.acquired, nullptr);
            }
            if (target.drawn != VK_NULL_HANDLE) {
                vkDestroySemaphore(g_device, target.drawn, nullptr);
            }
        }
        if (g_pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(g_device, g_pool, nullptr);
        }
    }
    for (Target& target : g_targets) {
        if (target.surface != VK_NULL_HANDLE && g_instance != VK_NULL_HANDLE) {
            vkDestroySurfaceKHR(g_instance, target.surface, nullptr);
        }
        if (target.window != nullptr) {
            ANativeWindow_release(target.window);
        }
        target = Target{};
    }
    if (g_device != VK_NULL_HANDLE) {
        if (g_negotiation != nullptr && g_negotiation->destroy_device != nullptr) {
            g_negotiation->destroy_device();
        }
        vkDestroyDevice(g_device, nullptr);
    }
    if (g_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(g_instance, nullptr);
    }
    g_instance = VK_NULL_HANDLE;
    g_gpu = VK_NULL_HANDLE;
    g_device = VK_NULL_HANDLE;
    g_queue = g_present_queue = VK_NULL_HANDLE;
    g_pool = VK_NULL_HANDLE;
    g_read = ReadBack{};
    g_interface = {};
    g_negotiation = nullptr;
    g_picture = VK_NULL_HANDLE;
    g_picture_waits.clear();
    g_sync = 0;
    g_started = false;
}

} // namespace ReaderLibretro::VulkanHost

#endif // READER_LIBRETRO_VULKAN
