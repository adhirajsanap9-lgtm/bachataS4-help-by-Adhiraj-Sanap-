// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include <vulkan/vulkan.h>

namespace VideoCore {

/**
 * Serializes compiled Adreno/Turnip VkPipelineCache blobs to Android internal storage
 * so heavy AAA titles (God of War, RE Village, TLOU) do not recompile shaders on every boot.
 */
class VkPipelineCacheSerializer {
public:
    VkPipelineCacheSerializer() = default;
    ~VkPipelineCacheSerializer() {
        Destroy();
    }

    VkPipelineCacheSerializer(const VkPipelineCacheSerializer&) = delete;
    VkPipelineCacheSerializer& operator=(const VkPipelineCacheSerializer&) = delete;

    /// Loads an existing disk cache if compatible with the current GPU/driver UUID, or creates new.
    bool Initialize(VkDevice device, VkPhysicalDevice physical_device,
                    const std::filesystem::path& cache_file_path) {
        if (device == VK_NULL_HANDLE || physical_device == VK_NULL_HANDLE) {
            return false;
        }
        device_ = device;
        cache_path_ = cache_file_path;

        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(physical_device, &props);

        std::vector<std::uint8_t> initial_blob = LoadValidatedBlob(props);

        VkPipelineCacheCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
        create_info.initialDataSize = initial_blob.size();
        create_info.pInitialData = initial_blob.empty() ? nullptr : initial_blob.data();

        if (vkCreatePipelineCache(device_, &create_info, nullptr, &pipeline_cache_) !=
            VK_SUCCESS) {
            // Fallback to empty cache if driver rejected stale blob
            create_info.initialDataSize = 0;
            create_info.pInitialData = nullptr;
            if (vkCreatePipelineCache(device_, &create_info, nullptr, &pipeline_cache_) !=
                VK_SUCCESS) {
                return false;
            }
        }

        initialized_ = true;
        return true;
    }

    /// Flushes the updated pipeline cache safely to disk (call during pause/shutdown).
    bool SaveToDisk() const {
        if (!initialized_ || pipeline_cache_ == VK_NULL_HANDLE || cache_path_.empty()) {
            return false;
        }

        std::size_t data_size = 0;
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &data_size, nullptr) != VK_SUCCESS ||
            data_size == 0) {
            return false;
        }

        std::vector<std::uint8_t> blob(data_size);
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &data_size, blob.data()) !=
            VK_SUCCESS) {
            return false;
        }

        std::error_code ec{};
        std::filesystem::create_directories(cache_path_.parent_path(), ec);

        const auto temp_path = cache_path_.string() + ".tmp";
        std::ofstream out{temp_path, std::ios::binary | std::ios::trunc};
        if (!out.is_open()) {
            return false;
        }

        out.write(reinterpret_cast<const char*>(blob.data()),
                  static_cast<std::streamsize>(blob.size()));
        out.close();

        std::filesystem::rename(temp_path, cache_path_, ec);
        return !ec;
    }

    [[nodiscard]] VkPipelineCache GetHandle() const noexcept {
        return pipeline_cache_;
    }

    void Destroy() noexcept {
        if (initialized_ && device_ != VK_NULL_HANDLE && pipeline_cache_ != VK_NULL_HANDLE) {
            SaveToDisk();
            vkDestroyPipelineCache(device_, pipeline_cache_, nullptr);
            pipeline_cache_ = VK_NULL_HANDLE;
        }
        initialized_ = false;
    }

private:
    [[nodiscard]] std::vector<std::uint8_t> LoadValidatedBlob(
        const VkPhysicalDeviceProperties& props) const {
        std::ifstream in{cache_path_, std::ios::binary | std::ios::ate};
        if (!in.is_open()) {
            return {};
        }

        const auto end_pos = in.tellg();
        if (end_pos <= static_cast<std::streamoff>(sizeof(VkPipelineCacheHeaderVersionOne))) {
            return {};
        }

        std::vector<std::uint8_t> buffer(static_cast<std::size_t>(end_pos));
        in.seekg(0, std::ios::beg);
        in.read(reinterpret_cast<char*>(buffer.data()), end_pos);

        // Validate Vulkan header vendorID, deviceID, and pipelineCacheUUID to prevent driver crashes
        const auto* header =
            reinterpret_cast<const VkPipelineCacheHeaderVersionOne*>(buffer.data());
        if (header->headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE ||
            header->vendorID != props.vendorID || header->deviceID != props.deviceID) {
            return {};
        }

        for (std::size_t i = 0; i < VK_UUID_SIZE; ++i) {
            if (header->pipelineCacheUUID[i] != props.pipelineCacheUUID[i]) {
                return {};
            }
        }

        return buffer;
    }

    VkDevice device_{VK_NULL_HANDLE};
    VkPipelineCache pipeline_cache_{VK_NULL_HANDLE};
    std::filesystem::path cache_path_{};
    bool initialized_{false};
};

} // namespace VideoCore
