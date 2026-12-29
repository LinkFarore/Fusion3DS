// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "tests/fusion/picture_bench_window.h"

#ifdef ENABLE_VULKAN

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <limits>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/renderer_vulkan/vk_platform.h"
#ifdef _WIN32
#include "tests/fusion/picture_bench_win.h"
#endif

namespace Fusion::Bench {

namespace {

#ifdef _WIN32
// Drivers for Windows only draw for a window. The bench has one that is never shown.
constexpr auto SurfaceType = Frontend::WindowSystemType::Windows;
constexpr const char* SurfaceExtension = "VK_KHR_win32_surface";
#else
constexpr auto SurfaceType = Frontend::WindowSystemType::Offscreen;
constexpr const char* SurfaceExtension = VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME;
#endif

/// Reads what the renderer gives to the window. It stands between the renderer and three functions
/// of the driver: the ones that make the window's images, give one of them to the renderer, and
/// show it.
class Watcher {
public:
    void Start() {
        auto& driver = VULKAN_HPP_DEFAULT_DISPATCHER;
        create = std::exchange(driver.vkCreateSwapchainKHR, &OnCreate);
        acquire = std::exchange(driver.vkAcquireNextImageKHR, &OnAcquire);
        present = std::exchange(driver.vkQueuePresentKHR, &OnPresent);
        time_for_image = std::chrono::milliseconds{};
        count = 0;
        times_made = 0;
        shown = {};
        swapchains.clear();
    }

    void Stop() {
        auto& driver = VULKAN_HPP_DEFAULT_DISPATCHER;
        driver.vkCreateSwapchainKHR = create;
        driver.vkAcquireNextImageKHR = acquire;
        driver.vkQueuePresentKHR = present;
    }

    std::mutex mutex;
    Picture shown;
    u64 count = 0;
    /// How often the window's images were made, and whether the newest wait for the monitor
    u32 times_made = 0;
    bool waits_for_monitor = false;
    /// How long it takes until the monitor gives back another image
    std::atomic<std::chrono::milliseconds> time_for_image{};

private:
    struct Swapchain {
        VkDevice device{};
        u32 queue_family{};
        VkFormat format{};
        VkExtent2D extent{};
        std::vector<VkImage> images;
    };

    static VKAPI_ATTR VkResult VKAPI_CALL OnCreate(VkDevice device,
                                                   const VkSwapchainCreateInfoKHR* info,
                                                   const VkAllocationCallbacks* allocator,
                                                   VkSwapchainKHR* swapchain);
    static VKAPI_ATTR VkResult VKAPI_CALL OnAcquire(VkDevice device, VkSwapchainKHR swapchain,
                                                    u64 timeout, VkSemaphore semaphore,
                                                    VkFence fence, u32* image);
    static VKAPI_ATTR VkResult VKAPI_CALL OnPresent(VkQueue queue, const VkPresentInfoKHR* info);

    Picture Copy(VkQueue queue, const VkPresentInfoKHR& info, const Swapchain& swapchain,
                 VkImage image);

    PFN_vkCreateSwapchainKHR create{};
    PFN_vkAcquireNextImageKHR acquire{};
    PFN_vkQueuePresentKHR present{};
    std::chrono::steady_clock::time_point next_image{};
    std::unordered_map<VkSwapchainKHR, Swapchain> swapchains;
};

Watcher watcher;

VkResult Watcher::OnCreate(VkDevice device, const VkSwapchainCreateInfoKHR* info,
                           const VkAllocationCallbacks* allocator, VkSwapchainKHR* swapchain) {
    const VkResult result = watcher.create(device, info, allocator, swapchain);
    if (result == VK_SUCCESS) {
        Swapchain made{
            device, info->pQueueFamilyIndices[0], info->imageFormat, info->imageExtent, {}};
        u32 images = 0;
        auto& driver = VULKAN_HPP_DEFAULT_DISPATCHER;
        driver.vkGetSwapchainImagesKHR(device, *swapchain, &images, nullptr);
        made.images.resize(images);
        driver.vkGetSwapchainImagesKHR(device, *swapchain, &images, made.images.data());
        std::scoped_lock lock{watcher.mutex};
        watcher.swapchains[*swapchain] = std::move(made);
        ++watcher.times_made;
        watcher.waits_for_monitor = info->presentMode == VK_PRESENT_MODE_FIFO_KHR;
    }
    return result;
}

VkResult Watcher::OnAcquire(VkDevice device, VkSwapchainKHR swapchain, u64 timeout,
                            VkSemaphore semaphore, VkFence fence, u32* image) {
    using namespace std::chrono;
    if (const auto time_for_image = watcher.time_for_image.load(); time_for_image.count() != 0) {
        const auto now = steady_clock::now();
        const auto wait = std::max(watcher.next_image - now, steady_clock::duration{});
        if (static_cast<u64>(duration_cast<nanoseconds>(wait).count()) > timeout) {
            std::this_thread::sleep_for(nanoseconds{timeout});
            return timeout == 0 ? VK_NOT_READY : VK_TIMEOUT;
        }
        std::this_thread::sleep_for(wait);
        watcher.next_image = now + wait + time_for_image;
    }
    return watcher.acquire(device, swapchain, timeout, semaphore, fence, image);
}

VkResult Watcher::OnPresent(VkQueue queue, const VkPresentInfoKHR* info) {
    {
        std::scoped_lock lock{watcher.mutex};
        ++watcher.count;
        const auto swapchain = watcher.swapchains.find(info->pSwapchains[0]);
        if (swapchain != watcher.swapchains.end()) {
            watcher.shown = watcher.Copy(queue, *info, swapchain->second,
                                         swapchain->second.images[info->pImageIndices[0]]);
        }
    }
    return watcher.present(queue, info);
}

Picture Watcher::Copy(VkQueue queue, const VkPresentInfoKHR& info, const Swapchain& swapchain,
                      VkImage image) {
    const auto& driver = VULKAN_HPP_DEFAULT_DISPATCHER;
    const VkDevice device = swapchain.device;
    const auto [width, height] = swapchain.extent;
    const VkDeviceSize size = static_cast<VkDeviceSize>(width) * height * 4;

    const VkBufferCreateInfo buffer_info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                         .size = size,
                                         .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buffer{};
    driver.vkCreateBuffer(device, &buffer_info, nullptr, &buffer);
    VkMemoryRequirements requirements{};
    driver.vkGetBufferMemoryRequirements(device, buffer, &requirements);
    // Which kinds of memory the processor can read is not known here, so they are tried in turn.
    VkDeviceMemory memory{};
    void* mapped = nullptr;
    for (u32 type = 0; type < 32 && !mapped; ++type) {
        if (((requirements.memoryTypeBits >> type) & 1) == 0) {
            continue;
        }
        const VkMemoryAllocateInfo allocate_info{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                                 .allocationSize = requirements.size,
                                                 .memoryTypeIndex = type};
        if (driver.vkAllocateMemory(device, &allocate_info, nullptr, &memory) != VK_SUCCESS) {
            continue;
        }
        if (driver.vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) {
            driver.vkFreeMemory(device, memory, nullptr);
            memory = {};
            mapped = nullptr;
        }
    }
    if (!mapped) {
        driver.vkDestroyBuffer(device, buffer, nullptr);
        return {};
    }
    driver.vkBindBufferMemory(device, buffer, memory, 0);

    const VkCommandPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                            .queueFamilyIndex = swapchain.queue_family};
    VkCommandPool pool{};
    driver.vkCreateCommandPool(device, &pool_info, nullptr, &pool);
    const VkCommandBufferAllocateInfo commands_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    VkCommandBuffer commands{};
    driver.vkAllocateCommandBuffers(device, &commands_info, &commands);
    const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                         .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    driver.vkBeginCommandBuffer(commands, &begin);
    VkImageMemoryBarrier barrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    driver.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                &barrier);
    const VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                 .imageExtent = {width, height, 1}};
    driver.vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1,
                                  &copy);
    std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
    std::swap(barrier.oldLayout, barrier.newLayout);
    driver.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                &barrier);
    driver.vkEndCommandBuffer(commands);

    // It waits for the renderer's copy, and the driver then waits for this one.
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    const VkSubmitInfo submit{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                              .waitSemaphoreCount = 1,
                              .pWaitSemaphores = info.pWaitSemaphores,
                              .pWaitDstStageMask = &stage,
                              .commandBufferCount = 1,
                              .pCommandBuffers = &commands,
                              .signalSemaphoreCount = 1,
                              .pSignalSemaphores = info.pWaitSemaphores};
    driver.vkQueueSubmit(queue, 1, &submit, {});
    driver.vkQueueWaitIdle(queue);

    const bool is_bgr = swapchain.format == VK_FORMAT_B8G8R8A8_UNORM;
    Picture picture{width, height, {}};
    picture.pixels.resize(static_cast<std::size_t>(width) * height * 3);
    const u8* from = static_cast<const u8*>(mapped);
    for (std::size_t i = 0; i < picture.pixels.size(); i += 3, from += 4) {
        picture.pixels[i] = from[is_bgr ? 2 : 0];
        picture.pixels[i + 1] = from[1];
        picture.pixels[i + 2] = from[is_bgr ? 0 : 2];
    }

    driver.vkDestroyCommandPool(device, pool, nullptr);
    driver.vkDestroyBuffer(device, buffer, nullptr);
    driver.vkFreeMemory(device, memory, nullptr);
    return picture;
}

PFN_vkCreateGraphicsPipelines create_pipelines{};

VKAPI_ATTR VkResult VKAPI_CALL NoPipelines(VkDevice, VkPipelineCache, u32,
                                           const VkGraphicsPipelineCreateInfo*,
                                           const VkAllocationCallbacks*, VkPipeline* pipelines) {
    pipelines[0] = {};
    return VK_ERROR_OUT_OF_DEVICE_MEMORY;
}

class VulkanWindow final : public BenchWindow {
public:
    VulkanWindow() {
        window_info.type = SurfaceType;
#ifdef _WIN32
        window_info.render_surface = hidden.Handle();
#endif
        // The renderer makes the window's images anew when the size changes, and only the images
        // made while the watcher is there can be read.
        SetSize(8, 8);
    }

#ifdef _WIN32
    void SetSize(u32 width, u32 height) override {
        BenchWindow::SetSize(width, height);
        const auto& layout = GetFramebufferLayout();
        hidden.Resize(layout.width, layout.height);
    }
#endif

    void Watch(Core::System&) override {
        watcher.Start();
        auto layout = GetFramebufferLayout();
        SetSize(layout.width * 2, layout.height * 2);
    }
    void StopWatching() override {
        watcher.Stop();
    }
    void RefusePrograms(bool refuse) override {
        auto& driver = VULKAN_HPP_DEFAULT_DISPATCHER;
        if (refuse) {
            create_pipelines = std::exchange(driver.vkCreateGraphicsPipelines, &NoPipelines);
        } else {
            driver.vkCreateGraphicsPipelines = create_pipelines;
        }
    }
    Picture Read(Core::System&) override {
        std::scoped_lock lock{watcher.mutex};
        return watcher.shown;
    }
    u64 Count() override {
        std::scoped_lock lock{watcher.mutex};
        return watcher.count;
    }
    void SetTimeForImage(std::chrono::milliseconds time) override {
        watcher.time_for_image = time;
    }
    std::pair<u32, bool> TimesMade() override {
        std::scoped_lock lock{watcher.mutex};
        return {watcher.times_made, watcher.waits_for_monitor};
    }

#ifdef _WIN32
private:
    HiddenWindow hidden;
#endif
};

} // Anonymous namespace

std::unique_ptr<BenchWindow> MakeVulkanWindow(std::string& problem) {
    // The renderer ends the program when there is no driver, so it is looked for first.
    try {
        const auto library = Vulkan::OpenLibrary();
        const auto instance = Vulkan::CreateInstance(*library, SurfaceType, false, false);
        const auto extensions = vk::enumerateInstanceExtensionProperties();
        const bool can_show = std::ranges::any_of(extensions, [](const auto& extension) {
            return std::strcmp(extension.extensionName, SurfaceExtension) == 0;
        });
        if (!can_show) {
            problem = std::string{"Vulkan has no "} + SurfaceExtension;
            return nullptr;
        }
        if (instance->enumeratePhysicalDevices().empty()) {
            problem = "Vulkan has no graphics card";
            return nullptr;
        }
    } catch (const std::exception& error) {
        problem = error.what();
        return nullptr;
    }
    return std::make_unique<VulkanWindow>();
}

} // namespace Fusion::Bench

#else

namespace Fusion::Bench {

std::unique_ptr<BenchWindow> MakeVulkanWindow(std::string& problem) {
    problem = "this build has no Vulkan";
    return nullptr;
}

} // namespace Fusion::Bench

#endif
