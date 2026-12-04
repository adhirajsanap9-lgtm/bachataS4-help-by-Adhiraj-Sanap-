// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vulkan/vulkan.h>

#include "core/arm64_fex_optimizer.hpp"
#include "video_core/adreno_uma_memory_budget.hpp"
#include "video_core/smart_texture_lru_clamper.hpp"
#include "video_core/vk_frame_arena_optimizer.hpp"

namespace Core {

struct BachataPerfConfig {
    bool is_12gb_ram_device{true};
    std::uint64_t lru_reclaim_batch_bytes{256ULL * 1024ULL * 1024ULL};
};

/**
 * Central performance coordinator for Bachata S4 v0.2.8.
 * Binds Adreno UMA memory tracking, LRU mipmap clamping, Vulkan frame arenas,
 * and FEXCore ARM64 cache limits into a clean 3-call lifecycle.
 */
class PerfOrchestrator {
public:
    using TextureEvictCallback = std::function<void(const std::vector<std::uint64_t>&)>;
    using JitFlushCallback = std::function<void()>;

    explicit PerfOrchestrator(const BachataPerfConfig& config = {})
        : config_{config},
          uma_budget_{},
          texture_clamper_{config.is_12gb_ram_device},
          fex_budget_{config.is_12gb_ram_device},
          frame_arena_{} {}

    ~PerfOrchestrator() {
        Shutdown();
    }

    /// Call once when Vulkan device and queue are created.
    void Initialize(VkPhysicalDevice physical_device, VkDevice device,
                    std::uint32_t graphics_queue_family) {
        uma_budget_.Initialize(physical_device);
        uma_budget_.StartWatchdog();
        frame_arena_.Initialize(device, graphics_queue_family, config_.is_12gb_ram_device);
    }

    /// Call at the start of every rendered frame to reset arenas and handle Android RAM pressure.
    void OnFrameBegin(std::uint64_t frame_index, const TextureEvictCallback& on_evict_textures,
                      const JitFlushCallback& on_flush_jit) {
        frame_arena_.BeginFrame(frame_index);

        const auto pressure = uma_budget_.GetPressureLevel();
        if (pressure != VideoCore::MemoryPressureLevel::Normal && on_evict_textures) {
            auto candidates = texture_clamper_.CollectEvictionCandidates(
                frame_index, pressure, config_.lru_reclaim_batch_bytes);
            if (!candidates.empty()) {
                on_evict_textures(candidates);
            }
        }

        if ((fex_budget_.IsFlushRequested() ||
             pressure == VideoCore::MemoryPressureLevel::Critical) &&
            on_flush_jit) {
            on_flush_jit();
        }
    }

    void Shutdown() {
        uma_budget_.StopWatchdog();
        frame_arena_.Destroy();
    }

    [[nodiscard]] VideoCore::AdrenoUmaMemoryBudget& GetUmaBudget() noexcept {
        return uma_budget_;
    }

    [[nodiscard]] VideoCore::SmartTextureLruClamper& GetTextureClamper() noexcept {
        return texture_clamper_;
    }

    [[nodiscard]] BoundedFexJitBudget& GetFexBudget() noexcept {
        return fex_budget_;
    }

    [[nodiscard]] VideoCore::VkFrameArenaOptimizer& GetFrameArena() noexcept {
        return frame_arena_;
    }

private:
    BachataPerfConfig config_{};
    VideoCore::AdrenoUmaMemoryBudget uma_budget_;
    VideoCore::SmartTextureLruClamper texture_clamper_;
    BoundedFexJitBudget fex_budget_;
    VideoCore::VkFrameArenaOptimizer frame_arena_;
};

} // namespace Core
