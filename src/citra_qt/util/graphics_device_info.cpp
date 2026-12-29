// Copyright 2023-2024 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include "citra_qt/util/graphics_device_info.h"

#ifdef ENABLE_OPENGL
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#endif

#ifdef ENABLE_VULKAN
#include <string_view>
#include "video_core/renderer_vulkan/vk_instance.h"
#endif

#ifdef ENABLE_OPENGL
QString GetOpenGLRenderer() {
    QOffscreenSurface surface;
    surface.create();

    QOpenGLContext context;
    if (context.create()) {
        context.makeCurrent(&surface);
        return QString::fromUtf8(
            reinterpret_cast<const char*>(context.functions()->glGetString(GL_RENDERER)));
    } else {
        return QStringLiteral("");
    }
}
#endif

#ifdef ENABLE_VULKAN
static Fusion::Presets::Card KindOf(const vk::PhysicalDeviceProperties& properties) {
    using enum Fusion::Presets::Card;
    if (std::string_view{properties.deviceName.data()}.starts_with("Apple")) {
        return Apple;
    }
    switch (properties.deviceType) {
    case vk::PhysicalDeviceType::eDiscreteGpu:
        return Dedicated;
    case vk::PhysicalDeviceType::eIntegratedGpu:
        return Integrated;
    case vk::PhysicalDeviceType::eCpu:
        return Software;
    default:
        return Unknown;
    }
}

std::vector<Fusion::Presets::Device> GetVulkanPhysicalDevices() {
    std::vector<Fusion::Presets::Device> result;
    try {
        Vulkan::Instance instance{};
        const auto physical_devices = instance.GetPhysicalDevices();

        for (const vk::PhysicalDevice physical_device : physical_devices) {
            const vk::PhysicalDeviceProperties properties = physical_device.getProperties();
            result.push_back({std::string{properties.deviceName.data()}, KindOf(properties)});
        }
    } catch (const std::runtime_error& err) {
        LOG_ERROR(Frontend, "Error occured while querying for physical devices: {}", err.what());
    }

    return result;
}
#endif
