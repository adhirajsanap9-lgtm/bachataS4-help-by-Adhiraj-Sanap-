// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vulkan/vulkan.h>

namespace VideoCore {

/// Represents the current Android system memory pressure level on 12GB/16GB devices.
enum class MemoryPressureLevel : std::uint8_t {
    Normal,   ///< More than 2.2 GB free physical RAM.
    Pressure, ///< Between 1.2 GB and 2.2 GB free RAM; begin trimming caches.
    Critical, ///< Below 1.2 GB free RAM; Android LMK termination imminent.
};

/// Configuration thresholds tuned for 12GB RAM Android flagships (Snapdragon 8 Gen 2/3/Elite).
struct UmaBudgetConfig {
    std::uint64_t pressure_threshold_bytes{2200ULL * 1024ULL * 1024ULL};
    std::uint64_t critical_threshold_bytes{1200ULL * 1024ULL * 1024ULL};
    std::uint32_t poll_interval_ms{250};
    bool enable_zero_copy_uma{true};
};

/**
 * Monitors physical LPDDR5X RAM availability on Android Bionic and selects zero-copy
 * Unified Memory Architecture (UMA) Vulkan heaps to prevent duplicate staging allocations.
 */
class AdrenoUmaMemoryBudget {
public:
    explicit AdrenoUmaMemoryBudget(const UmaBudgetConfig& config = {});
    ~AdrenoUmaMemoryBudget();

    AdrenoUmaMemoryBudget(const AdrenoUmaMemoryBudget&) = delete;
    AdrenoUmaMemoryBudget& operator=(const AdrenoUmaMemoryBudget&) = delete;

    /// Initializes UMA heap detection against the active Vulkan physical device.
    void Initialize(VkPhysicalDevice physical_device);

    /// Starts the background low-overhead /proc/meminfo pressure watchdog.
    void StartWatchdog();

    /// Stops the background pressure watchdog cleanly.
    void StopWatchdog();

    /// Returns true if the GPU supports zero-copy DEVICE_LOCAL | HOST_VISIBLE memory.
    [[nodiscard]] bool IsZeroCopyUmaSupported() const noexcept {
        return has_zero_copy_uma_;
    }

    /// Returns the optimal Vulkan memory type index for zero-copy Garlic/Onion aliasing.
    [[nodiscard]] std::uint32_t GetZeroCopyMemoryTypeIndex() const noexcept {
        return zero_copy_memory_type_;
    }

    /// Returns the latest atomic memory pressure level without locking.
    [[nodiscard]] MemoryPressureLevel GetPressureLevel() const noexcept {
        return current_pressure_.load(std::memory_order_acquire);
    }

    /// Returns the latest available system RAM in bytes read from Android /proc/meminfo.
    [[nodiscard]] std::uint64_t GetAvailableSystemRamBytes() const noexcept {
        return available_ram_bytes_.load(std::memory_order_acquire);
    }

    /// Releases unused heap pages back to Android Bionic kernel via madvise(MADV_DONTNEED).
    static void TrimUnusedPages(void* address, std::size_t length_bytes) noexcept;

private:
    void WatchdogLoop();
    [[nodiscard]] static std::uint64_t QueryAndroidMemAvailableBytes() noexcept;

    UmaBudgetConfig config_{};
    bool has_zero_copy_uma_{false};
    std::uint32_t zero_copy_memory_type_{UINT32_MAX};

    alignas(64) std::atomic<MemoryPressureLevel> current_pressure_{MemoryPressureLevel::Normal};
    alignas(64) std::atomic<std::uint64_t> available_ram_bytes_{0};
    std::atomic<bool> running_{false};
    std::thread watchdog_thread_{};
};

} // namespace VideoCore
