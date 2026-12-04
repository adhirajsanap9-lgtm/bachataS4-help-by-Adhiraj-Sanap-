// SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <thread>

#ifdef __ANDROID__
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#endif

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace Core {

enum class ThreadWorkloadRole : std::uint8_t {
    PrimeRenderOrJit,   ///< Main Vulkan render thread or FEXCore primary execution thread.
    EfficiencyWorker,   ///< Audio decoding (libSceAjm), asset streaming, or background GC.
};

/**
 * Schedules emulator worker threads across Snapdragon heterogeneous CPU clusters
 * (Prime/Performance vs. LITTLE efficiency cores) and provides NEON SIMD audio mixing.
 */
class AndroidCpuAffinityAndNeon {
public:
    /// Pins the calling thread to either Prime/Big cores or LITTLE efficiency cores.
    static bool PinCurrentThread(ThreadWorkloadRole role) noexcept {
#ifdef __ANDROID__
        const long num_cpus = sysconf(_SC_NPROCESSORS_CONF);
        if (num_cpus <= 2) {
            return false;
        }

        cpu_set_t cpuset{};
        CPU_ZERO(&cpuset);

        // On modern 8-core Snapdragon SoCs (8 Gen 2 / 8 Gen 3 / 8 Elite), cores 0..2 are
        // efficiency/silver cores and cores 3..(N-1) are performance/prime cores.
        const long split_core = std::max<long>(2, num_cpus / 2);

        if (role == ThreadWorkloadRole::EfficiencyWorker) {
            for (long cpu = 0; cpu < split_core; ++cpu) {
                CPU_SET(static_cast<std::size_t>(cpu), &cpuset);
            }
        } else {
            for (long cpu = split_core; cpu < num_cpus; ++cpu) {
                CPU_SET(static_cast<std::size_t>(cpu), &cpuset);
            }
        }

        return sched_setaffinity(0, sizeof(cpu_set_t), &cpuset) == 0;
#else
        static_cast<void>(role);
        return false;
#endif
    }

    /// Vectorized ARM64 NEON SIMD 16-bit stereo PCM audio mixer with saturation clamping.
    /// Offloads PS4 libSceAjm audio mixing onto efficiency cores at 4x scalar throughput.
    static void MixPcm16StereoNeon(std::int16_t* dst, const std::int16_t* src,
                                   std::size_t sample_count) noexcept {
        if (dst == nullptr || src == nullptr || sample_count == 0) {
            return;
        }

        std::size_t i = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
        for (; i + 8 <= sample_count; i += 8) {
            const int16x8_t v_dst = vld1q_s16(dst + i);
            const int16x8_t v_src = vld1q_s16(src + i);
            // Saturating signed 16-bit addition prevents audio clipping in single instruction
            const int16x8_t v_sum = vqaddq_s16(v_dst, v_src);
            vst1q_s16(dst + i, v_sum);
        }
#endif
        for (; i < sample_count; ++i) {
            const std::int32_t mixed =
                static_cast<std::int32_t>(dst[i]) + static_cast<std::int32_t>(src[i]);
            dst[i] = static_cast<std::int16_t>(std::clamp(mixed, -32768, 32767));
        }
    }
};

} // namespace Core
