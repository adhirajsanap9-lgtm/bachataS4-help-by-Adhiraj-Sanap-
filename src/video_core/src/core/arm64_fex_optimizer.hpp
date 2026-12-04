// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <cstdint>
#include <thread>

namespace Core {

/**
 * Replaces x86 PAUSE busy-wait spinlocks (common in God of War & TLOU job schedulers)
 * with native ARM64 YIELD/WFE hints to prevent thermal throttling on Oryon & Cortex-X4 cores.
 */
class Arm64SpinlockYielder {
public:
    static inline void CpuRelax() noexcept {
#if defined(__aarch64__) || defined(_M_ARM64)
        asm volatile("yield" ::: "memory");
#else
        std::this_thread::yield();
#endif
    }

    static inline void AdaptiveBackoff(std::uint32_t& spin_count) noexcept {
        if (spin_count < 16) {
            CpuRelax();
        } else if (spin_count < 64) {
            CpuRelax();
            CpuRelax();
            CpuRelax();
            CpuRelax();
        } else {
            std::this_thread::yield();
        }
        ++spin_count;
    }
};

/**
 * Enforces a bounded ring-buffer memory ceiling on FEXCore translated x86-64 JIT code blocks
 * so long AAA gameplay sessions do not creep into Android's Low Memory Killer zone.
 */
class BoundedFexJitBudget {
public:
    explicit BoundedFexJitBudget(bool is_12gb_ram_device = true) noexcept
        : max_cache_bytes_{is_12gb_ram_device ? (384ULL * 1024ULL * 1024ULL)
                                              : (768ULL * 1024ULL * 1024ULL)} {}

    /// Attempts to reserve space for a newly translated x86-64 basic block.
    /// Returns false if a ring-buffer flush/invalidation pass is required first.
    [[nodiscard]] bool TryAllocateCodeBlock(std::uint64_t block_size_bytes) noexcept {
        const std::uint64_t current = used_cache_bytes_.load(std::memory_order_acquire);
        if (current + block_size_bytes > max_cache_bytes_) {
            flush_requested_.store(true, std::memory_order_release);
            return false;
        }
        used_cache_bytes_.fetch_add(block_size_bytes, std::memory_order_relaxed);
        return true;
    }

    /// Resets tracked JIT cache usage after FEXCore invalidates cold translation blocks.
    void NotifyCacheTrimmed(std::uint64_t reclaimed_bytes) noexcept {
        std::uint64_t current = used_cache_bytes_.load(std::memory_order_acquire);
        while (current > 0) {
            const std::uint64_t next = (current > reclaimed_bytes) ? (current - reclaimed_bytes) : 0;
            if (used_cache_bytes_.compare_exchange_weak(current, next, std::memory_order_acq_rel)) {
                break;
            }
        }
        flush_requested_.store(false, std::memory_order_release);
    }

    [[nodiscard]] bool IsFlushRequested() const noexcept {
        return flush_requested_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::uint64_t GetUsedBytes() const noexcept {
        return used_cache_bytes_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::uint64_t GetMaxBudgetBytes() const noexcept {
        return max_cache_bytes_;
    }

private:
    std::uint64_t max_cache_bytes_{384ULL * 1024ULL * 1024ULL};
    alignas(64) std::atomic<std::uint64_t> used_cache_bytes_{0};
    alignas(64) std::atomic<bool> flush_requested_{false};
};

} // namespace Core

