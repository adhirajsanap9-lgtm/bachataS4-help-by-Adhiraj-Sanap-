// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <vector>
#include <vulkan/vulkan.h>

namespace VideoCore {

/**
 * Optimizes Vulkan memory and image layout barriers for Qualcomm Adreno Tile-Based
 * Deferred Rendering (TBDR) architectures (Adreno 740 / 750 / 8-series).
 * Prevents unnecessary GMEM tile flushes to LPDDR5X RAM during heavy AAA render passes.
 */
class AdrenoTbdrBarrierOptimizer {
public:
    AdrenoTbdrBarrierOptimizer() = default;

    /// Batches multiple image barriers into a single vkCmdPipelineBarrier call to minimize
    /// Adreno driver overhead and prevent redundant tile-binning restarts.
    void QueueImageTransition(VkImage image, VkImageLayout old_layout, VkImageLayout new_layout,
                              VkImageAspectFlags aspect_mask, std::uint32_t base_mip = 0,
                              std::uint32_t mip_count = 1) {
        if (image == VK_NULL_HANDLE || old_layout == new_layout) {
            return;
        }

        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = old_layout;
        barrier.newLayout = new_layout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = aspect_mask;
        barrier.subresourceRange.baseMipLevel = base_mip;
        barrier.subresourceRange.levelCount = mip_count;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;

        DeduceTightAccessMasks(old_layout, new_layout, barrier.srcAccessMask, barrier.dstAccessMask,
                               accumulated_src_stage_, accumulated_dst_stage_);

        pending_barriers_.push_back(barrier);
    }

    /// Flushes all queued barriers in one tight submission with exact pipeline stage masks.
    void FlushBarriers(VkCommandBuffer cmd_buffer) noexcept {
        if (pending_barriers_.empty() || cmd_buffer == VK_NULL_HANDLE) {
            return;
        }

        const VkPipelineStageFlags src_stage =
            (accumulated_src_stage_ != 0) ? accumulated_src_stage_
                                          : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        const VkPipelineStageFlags dst_stage =
            (accumulated_dst_stage_ != 0) ? accumulated_dst_stage_
                                          : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

        vkCmdPipelineBarrier(cmd_buffer, src_stage, dst_stage, VK_DEPENDENCY_BY_REGION_BIT, 0,
                             nullptr, 0, nullptr,
                             static_cast<std::uint32_t>(pending_barriers_.size()),
                             pending_barriers_.data());

        pending_barriers_.clear();
        accumulated_src_stage_ = 0;
        accumulated_dst_stage_ = 0;
    }

    [[nodiscard]] std::size_t GetPendingCount() const noexcept {
        return pending_barriers_.size();
    }

private:
    static void DeduceTightAccessMasks(VkImageLayout old_layout, VkImageLayout new_layout,
                                       VkAccessFlags& src_access, VkAccessFlags& dst_access,
                                       VkPipelineStageFlags& src_stage,
                                       VkPipelineStageFlags& dst_stage) noexcept {
        switch (old_layout) {
        case VK_IMAGE_LAYOUT_UNDEFINED:
            src_access = 0;
            src_stage |= VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            src_access = VK_ACCESS_TRANSFER_WRITE_BIT;
            src_stage |= VK_PIPELINE_STAGE_TRANSFER_BIT;
            break;
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            src_access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            src_stage |= VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            break;
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            src_access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            src_stage |= VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            break;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            src_access = VK_ACCESS_SHADER_READ_BIT;
            src_stage |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            break;
        default:
            src_access = VK_ACCESS_MEMORY_WRITE_BIT;
            src_stage |= VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            break;
        }

        switch (new_layout) {
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            dst_access = VK_ACCESS_TRANSFER_WRITE_BIT;
            dst_stage |= VK_PIPELINE_STAGE_TRANSFER_BIT;
            break;
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
            dst_access = VK_ACCESS_TRANSFER_READ_BIT;
            dst_stage |= VK_PIPELINE_STAGE_TRANSFER_BIT;
            break;
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            dst_access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            dst_stage |= VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            break;
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            dst_access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                         VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            dst_stage |= VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
            break;
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            dst_access = VK_ACCESS_SHADER_READ_BIT;
            dst_stage |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            break;
        default:
            dst_access = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            dst_stage |= VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            break;
        }
    }

    std::vector<VkImageMemoryBarrier> pending_barriers_{};
    VkPipelineStageFlags accumulated_src_stage_{0};
    VkPipelineStageFlags accumulated_dst_stage_{0};
};

} // namespace VideoCore
