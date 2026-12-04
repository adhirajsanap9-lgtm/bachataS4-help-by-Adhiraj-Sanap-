// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <vulkan/vulkan.h>

namespace VideoCore {

/**
 * Ring-buffered per-frame Vulkan descriptor and command pool arena.
 * Eliminates heap fragmentation and driver overhead caused by RE Engine (Resident Evil Village)
 * allocating thousands of transient descriptors and command buffers per frame.
 */
class VkFrameArenaOptimizer {
public:
    static constexpr std::uint32_t kFramesInFlight = 3;

    VkFrameArenaOptimizer() = default;
    ~VkFrameArenaOptimizer() {
        Destroy();
    }

    VkFrameArenaOptimizer(const VkFrameArenaOptimizer&) = delete;
    VkFrameArenaOptimizer& operator=(const VkFrameArenaOptimizer&) = delete;

    /// Pre-allocates fixed ring-buffered pools once at startup to prevent mid-game mallocs.
    bool Initialize(VkDevice device, std::uint32_t graphics_queue_family,
                    bool is_12gb_ram_profile = true) {
        if (device == VK_NULL_HANDLE) {
            return false;
        }
        device_ = device;

        const std::uint32_t max_sets = is_12gb_ram_profile ? 2048U : 4096U;
        const std::array<VkDescriptorPoolSize, 4> pool_sizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, max_sets * 2},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, max_sets * 4},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, max_sets * 2},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, max_sets},
        }};

        for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
            VkCommandPoolCreateInfo cmd_info{};
            cmd_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            cmd_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
            cmd_info.queueFamilyIndex = graphics_queue_family;

            if (vkCreateCommandPool(device_, &cmd_info, nullptr, &command_pools_[i]) !=
                VK_SUCCESS) {
                Destroy();
                return false;
            }

            VkDescriptorPoolCreateInfo desc_info{};
            desc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            desc_info.flags = 0; // Reset entire arena in O(1) instead of freeing individual sets
            desc_info.maxSets = max_sets;
            desc_info.poolSizeCount = static_cast<std::uint32_t>(pool_sizes.size());
            desc_info.pPoolSizes = pool_sizes.data();

            if (vkCreateDescriptorPool(device_, &desc_info, nullptr, &descriptor_pools_[i]) !=
                VK_SUCCESS) {
                Destroy();
                return false;
            }
        }

        initialized_ = true;
        return true;
    }

    /// Advances the frame ring index and resets the frame's pools in O(1) time with zero fragmentation.
    void BeginFrame(std::uint64_t frame_index) noexcept {
        if (!initialized_) {
            return;
        }
        current_slot_ = static_cast<std::uint32_t>(frame_index % kFramesInFlight);
        vkResetCommandPool(device_, command_pools_[current_slot_], 0);
        vkResetDescriptorPool(device_, descriptor_pools_[current_slot_], 0);
    }

    [[nodiscard]] VkCommandPool GetCurrentCommandPool() const noexcept {
        return command_pools_[current_slot_];
    }

    [[nodiscard]] VkDescriptorPool GetCurrentDescriptorPool() const noexcept {
        return descriptor_pools_[current_slot_];
    }

    void Destroy() noexcept {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }
        for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
            if (descriptor_pools_[i] != VK_NULL_HANDLE) {
                vkDestroyDescriptorPool(device_, descriptor_pools_[i], nullptr);
                descriptor_pools_[i] = VK_NULL_HANDLE;
            }
            if (command_pools_[i] != VK_NULL_HANDLE) {
                vkDestroyCommandPool(device_, command_pools_[i], nullptr);
                command_pools_[i] = VK_NULL_HANDLE;
            }
        }
        initialized_ = false;
    }

private:
    VkDevice device_{VK_NULL_HANDLE};
    std::array<VkCommandPool, kFramesInFlight> command_pools_{};
    std::array<VkDescriptorPool, kFramesInFlight> descriptor_pools_{};
    std::uint32_t current_slot_{0};
    bool initialized_{false};
};

} // namespace VideoCore
