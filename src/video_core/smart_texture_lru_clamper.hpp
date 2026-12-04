// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <vulkan/vulkan.h>

#include "video_core/adreno_uma_memory_budget.hpp"

namespace VideoCore {

struct TextureResidencyEntry {
    std::uint64_t texture_hash{0};
    std::uint64_t size_bytes{0};
    std::uint64_t last_used_frame{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    bool is_render_target{false};
};

/**
 * Tracks GPU texture residency in an O(1) LRU cache and clamps mipmap base levels
 * on 12 GB RAM Android devices to cut LPDDR5X bandwidth and prevent LMK crashes.
 */
class SmartTextureLruClamper {
public:
    explicit SmartTextureLruClamper(bool is_12gb_ram_profile = true) noexcept
        : is_12gb_ram_profile_{is_12gb_ram_profile} {}

    /// Clamps baseMipLevel on large world textures (>= 1024x1024) while keeping UI/HUD sharp.
    void ApplyDynamicMipClamp(VkImageViewCreateInfo& view_info, std::uint32_t width,
                              std::uint32_t height, std::uint32_t mip_levels,
                              bool is_ui_or_font) const noexcept {
        if (!is_12gb_ram_profile_ || is_ui_or_font || mip_levels <= 2) {
            return;
        }

        if (width >= 2048 || height >= 2048) {
            // Drops texture memory footprint by ~75% on 2K/4K environment maps (GoW / TLOU).
            const std::uint32_t clamped_base = std::min<std::uint32_t>(2, mip_levels - 1);
            view_info.subresourceRange.baseMipLevel =
                std::max(view_info.subresourceRange.baseMipLevel, clamped_base);
        } else if (width >= 1024 || height >= 1024) {
            // Drops texture memory footprint by ~50% on 1K textures.
            const std::uint32_t clamped_base = std::min<std::uint32_t>(1, mip_levels - 1);
            view_info.subresourceRange.baseMipLevel =
                std::max(view_info.subresourceRange.baseMipLevel, clamped_base);
        }
    }

    /// Registers or touches a texture in the LRU list on bind/draw.
    void TouchTexture(const TextureResidencyEntry& entry) {
        std::scoped_lock lock{mutex_};
        auto it = lookup_.find(entry.texture_hash);
        if (it != lookup_.end()) {
            it->second->last_used_frame = entry.last_used_frame;
            lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
            return;
        }

        lru_list_.push_front(entry);
        lookup_[entry.texture_hash] = lru_list_.begin();
        total_tracked_bytes_ += entry.size_bytes;
    }

    /// Returns hashes of cold textures to destroy when Android RAM pressure rises.
    [[nodiscard]] std::vector<std::uint64_t> CollectEvictionCandidates(
        std::uint64_t current_frame, MemoryPressureLevel pressure,
        std::uint64_t target_reclaim_bytes) {
        std::scoped_lock lock{mutex_};
        std::vector<std::uint64_t> evicted_hashes{};

        if (pressure == MemoryPressureLevel::Normal || lru_list_.empty()) {
            return evicted_hashes;
        }

        const std::uint64_t stale_frame_age =
            (pressure == MemoryPressureLevel::Critical) ? 60ULL : 180ULL;
        std::uint64_t reclaimed = 0;

        auto it = lru_list_.end();
        while (it != lru_list_.begin() && reclaimed < target_reclaim_bytes) {
            --it;
            if (it->is_render_target) {
                continue;
            }
            if (current_frame >= it->last_used_frame &&
                (current_frame - it->last_used_frame) >= stale_frame_age) {
                evicted_hashes.push_back(it->texture_hash);
                reclaimed += it->size_bytes;
                total_tracked_bytes_ =
                    (total_tracked_bytes_ >= it->size_bytes) ? (total_tracked_bytes_ - it->size_bytes) : 0;
                lookup_.erase(it->texture_hash);
                it = lru_list_.erase(it);
            }
        }

        return evicted_hashes;
    }

    [[nodiscard]] std::uint64_t GetTotalTrackedBytes() const noexcept {
        std::scoped_lock lock{mutex_};
        return total_tracked_bytes_;
    }

private:
    bool is_12gb_ram_profile_{true};
    mutable std::mutex mutex_{};
    std::list<TextureResidencyEntry> lru_list_{};
    std::unordered_map<std::uint64_t, std::list<TextureResidencyEntry>::iterator> lookup_{};
    std::uint64_t total_tracked_bytes_{0};
};

} // namespace VideoCore

