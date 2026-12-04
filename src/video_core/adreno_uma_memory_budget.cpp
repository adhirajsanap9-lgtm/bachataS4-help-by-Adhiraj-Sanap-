// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdio>
#include <cstring>

#ifdef __ANDROID__
#include <sys/mman.h>
#endif

#include "video_core/adreno_uma_memory_budget.hpp"

namespace VideoCore {

AdrenoUmaMemoryBudget::AdrenoUmaMemoryBudget(const UmaBudgetConfig& config) : config_{config} {}

AdrenoUmaMemoryBudget::~AdrenoUmaMemoryBudget() {
    StopWatchdog();
}

void AdrenoUmaMemoryBudget::Initialize(VkPhysicalDevice physical_device) {
    if (physical_device == VK_NULL_HANDLE || !config_.enable_zero_copy_uma) {
        has_zero_copy_uma_ = false;
        return;
    }

    VkPhysicalDeviceMemoryProperties mem_props{};
    vkGetPhysicalDeviceMemoryProperties(physical_device, &mem_props);

    constexpr VkMemoryPropertyFlags kUmaFlags =
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    for (std::uint32_t i = 0; i < mem_props.memoryTypeCount; ++i) {
        const VkMemoryPropertyFlags flags = mem_props.memoryTypes[i].propertyFlags;
        if ((flags & kUmaFlags) == kUmaFlags) {
            zero_copy_memory_type_ = i;
            has_zero_copy_uma_ = true;
            break;
        }
    }

    available_ram_bytes_.store(QueryAndroidMemAvailableBytes(), std::memory_order_release);
}

void AdrenoUmaMemoryBudget::StartWatchdog() {
    if (running_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    watchdog_thread_ = std::thread(&AdrenoUmaMemoryBudget::WatchdogLoop, this);
}

void AdrenoUmaMemoryBudget::StopWatchdog() {
    if (!running_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (watchdog_thread_.joinable()) {
        watchdog_thread_.join();
    }
}

void AdrenoUmaMemoryBudget::TrimUnusedPages(void* address, std::size_t length_bytes) noexcept {
#ifdef __ANDROID__
    if (address != nullptr && length_bytes >= 4096) {
        madvise(address, length_bytes, MADV_DONTNEED);
    }
#else
    static_cast<void>(address);
    static_cast<void>(length_bytes);
#endif
}

void AdrenoUmaMemoryBudget::WatchdogLoop() {
    while (running_.load(std::memory_order_acquire)) {
        const std::uint64_t avail = QueryAndroidMemAvailableBytes();
        if (avail > 0) {
            available_ram_bytes_.store(avail, std::memory_order_release);

            if (avail < config_.critical_threshold_bytes) {
                current_pressure_.store(MemoryPressureLevel::Critical, std::memory_order_release);
            } else if (avail < config_.pressure_threshold_bytes) {
                current_pressure_.store(MemoryPressureLevel::Pressure, std::memory_order_release);
            } else {
                current_pressure_.store(MemoryPressureLevel::Normal, std::memory_order_release);
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(config_.poll_interval_ms));
    }
}

std::uint64_t AdrenoUmaMemoryBudget::QueryAndroidMemAvailableBytes() noexcept {
#ifdef __ANDROID__
    std::FILE* file = std::fopen("/proc/meminfo", "r");
    if (file == nullptr) {
        return 0;
    }

    char line[128]{};
    std::uint64_t mem_available_kb = 0;

    while (std::fgets(line, sizeof(line), file) != nullptr) {
        if (std::strncmp(line, "MemAvailable:", 13) == 0) {
            std::sscanf(line + 13, "%llu", reinterpret_cast<unsigned long long*>(&mem_available_kb));
            break;
        }
    }

    std::fclose(file);
    return mem_available_kb * 1024ULL;
#else
    return 8ULL * 1024ULL * 1024ULL * 1024ULL;
#endif
}

} // namespace VideoCore
