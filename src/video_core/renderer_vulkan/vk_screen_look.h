// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include "common/math_util.h"
#include "fusion/gfx/screen_look.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {

class DescriptorUpdateQueue;
class Instance;
class RenderManager;
class Scheduler;

/// Fusion3DS: draws the console's screens with a look (see fusion/gfx/screen_look.h). Nothing of it
/// is made before a look is shown for the first time.
class LookDrawer {
public:
    explicit LookDrawer(const Instance& instance, Scheduler& scheduler,
                        RenderManager& renderpass_cache, DescriptorUpdateQueue& update_queue);
    ~LookDrawer();

    /// For each refresh, before anything is drawn. Takes over what a menu chose, and returns true
    /// if the picture is another one because of that.
    bool Update(vk::RenderPass present_pass, vk::ShaderModule present_vertex_shader);

    /// Whether there is a look and the driver can draw it
    bool IsOn() const {
        return is_on;
    }

    /// Averages a screen into its small picture, if the look needs that and it was not done since
    /// Update. This is a render pass of its own, so the one that presents must not have begun.
    void Shrink(u32 screen_id, vk::ImageView screen, const Common::Rectangle<f32>& texcoords);

    /// Binds all that draws a screen with the look, inside the pass that presents. The vertices and
    /// push constants are those of the usual picture. The size is that along the console's own
    /// width and height, like w and h in DrawSingleScreen.
    void Bind(u32 screen_id, vk::ImageView screen, vk::Sampler sampler,
              const Common::Rectangle<f32>& texcoords, f32 width, f32 height);

private:
    struct Parts;

    const Instance& instance;
    Scheduler& scheduler;
    RenderManager& renderpass_cache;
    DescriptorUpdateQueue& update_queue;

    Fusion::Look::ScreenLook look;
    bool is_on = false;
    bool has_failed = false;
    std::unique_ptr<Parts> parts;
};

} // namespace Vulkan
