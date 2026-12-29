// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <span>
#include "common/common_types.h"

namespace Pica {
struct OutputVertex;
}

namespace Pica {
struct DisplayTransferConfig;
struct MemoryFillConfig;
} // namespace Pica

namespace Fusion {
struct OcclusionView;
struct ShadowCaster;
struct ShadowView;
using ShadowRows = std::array<std::array<float, 4>, 3>;
} // namespace Fusion

namespace VideoCore {

enum class LoadCallbackStage {
    Prepare,
    Preload,
    Decompile,
    Build,
    Complete,
};
using DiskResourceLoadCallback =
    std::function<void(LoadCallbackStage, std::size_t, std::size_t, const std::string&)>;

/// Fusion3DS: what is built, by its name in the callback, while the loading screen waits for the
/// pipelines that the game is known to need, and how long it waits at most
constexpr const char* KnownShaders = "Known Shaders";
constexpr std::chrono::seconds MostTimeForKnownShaders{10};

class RasterizerInterface {
public:
    virtual ~RasterizerInterface() = default;

    /// Queues the primitive formed by the given vertices for rendering
    virtual void AddTriangle(const Pica::OutputVertex& v0, const Pica::OutputVertex& v1,
                             const Pica::OutputVertex& v2) = 0;

    /// Fusion3DS: draws triangles that share vertices. Nothing else may be queued.
    virtual void DrawMesh(std::span<const Pica::OutputVertex> vertices,
                          std::span<const std::array<u32, 3>> triangles);

    /// Draw the current batch of triangles
    virtual void DrawTriangles() = 0;

    /// Notify rasterizer that all caches should be flushed to 3DS memory
    virtual void FlushAll() = 0;

    /// Notify rasterizer that any caches of the specified region should be flushed to 3DS memory
    virtual void FlushRegion(PAddr addr, u32 size) = 0;

    /// Notify rasterizer that any caches of the specified region should be invalidated
    virtual void InvalidateRegion(PAddr addr, u32 size) = 0;

    /// Notify rasterizer that any caches of the specified region should be flushed to 3DS memory
    /// and invalidated
    virtual void FlushAndInvalidateRegion(PAddr addr, u32 size) = 0;

    /// Removes as much state as possible from the rasterizer in preparation for a save/load state
    virtual void ClearAll(bool flush) = 0;

    /// Attempt to use a faster method to perform a display transfer with is_texture_copy = 0
    virtual bool AccelerateDisplayTransfer(const Pica::DisplayTransferConfig&) {
        return false;
    }

    /// Attempt to use a faster method to perform a display transfer with is_texture_copy = 1
    virtual bool AccelerateTextureCopy(const Pica::DisplayTransferConfig&) {
        return false;
    }

    /// Attempt to use a faster method to fill a region
    virtual bool AccelerateFill(const Pica::MemoryFillConfig&) {
        return false;
    }

    /// Keeps a copy of the picture that a display transfer has just made. A copy stays until the
    /// next one with the same number.
    virtual bool KeepPicture([[maybe_unused]] u32 number,
                             [[maybe_unused]] const Pica::DisplayTransferConfig& config) {
        return false;
    }

    /// Shows a kept picture in place of the one it is a copy of, until the next call.
    virtual void ShowPicture([[maybe_unused]] std::optional<u32> number) {}

    /// Attempt to draw using hardware shaders
    virtual bool AccelerateDrawBatch([[maybe_unused]] bool is_indexed) {
        return false;
    }

    virtual void LoadDefaultDiskResources(
        [[maybe_unused]] const std::atomic_bool& stop_loading,
        [[maybe_unused]] const DiskResourceLoadCallback& callback) {}

    virtual void SwitchDiskResources([[maybe_unused]] u64 title_id) {}

    /// Fusion3DS: makes the next draws narrower, see fusion/gfx/widescreen.h
    virtual void SetWidescreen([[maybe_unused]] float scale, [[maybe_unused]] float edge) {}

    /// Fusion3DS: begins to keep what throws shadows in a new scene, see fusion/gfx/sun.h. There
    /// are places for ShadowScenes of them.
    virtual void BeginShadows([[maybe_unused]] u32 scene) {}

    /// Fusion3DS: also keeps the next draws, for the scene that they are in
    virtual void SetShadowCaster([[maybe_unused]] const std::optional<Fusion::ShadowCaster>& to) {}

    /// Fusion3DS: draws what was kept as the sun sees it, and then puts the shadows on the scene in
    /// the current framebuffer. `rows` tell where the sun sees what the vertex shader gives.
    virtual void DrawShadows([[maybe_unused]] u32 scene,
                             [[maybe_unused]] const Fusion::ShadowView& view,
                             [[maybe_unused]] const Fusion::ShadowRows& rows) {}

    /// Fusion3DS: forgets what was kept
    virtual void DropShadows([[maybe_unused]] u32 scene) {}

    /// Fusion3DS: shades the scene in the current framebuffer, see fusion/gfx/occlusion.h
    virtual void DrawOcclusion([[maybe_unused]] const Fusion::OcclusionView& view) {}

#ifdef ENABLE_FREECAM
    virtual void SetFreeCam([[maybe_unused]] const std::array<f32, 16>& matrix,
                            [[maybe_unused]] bool skip_2d) {}
#endif

    /// Returns true when the emulator crashed the last time it loaded the disk resources of the
    /// title, so loading them again may crash it again.
    virtual bool DiskResourcesLoadCrashed([[maybe_unused]] u64 title_id) {
        return false;
    }

    static void SetSwitchDiskResourcesCallback(const DiskResourceLoadCallback& callback) {
        switch_disk_resources_callback = callback;
    }

    void SetAccurateMul(bool accurate_mul_) {
        accurate_mul = accurate_mul_;
    }

protected:
    bool accurate_mul = false;

    // Rasterizer gets destroyed on reboot, so make the callback
    // static until a better solution is found.
    static DiskResourceLoadCallback switch_disk_resources_callback;
};
} // namespace VideoCore
