# SPDX-FileCopyrightText: Copyright 2026 Bachata S4 Contributors
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Drop-in CMake module for Bachata S4 v0.2.8 ARM64 Android Performance Subsystem

cmake_minimum_required(VERSION 3.22)

add_library(bachata_perf_subsystem STATIC
    src/core/arm64_fex_optimizer.hpp
    src/core/perf_orchestrator.hpp
    src/video_core/adreno_uma_memory_budget.hpp
    src/video_core/adreno_uma_memory_budget.cpp
    src/video_core/smart_texture_lru_clamper.hpp
    src/video_core/vk_frame_arena_optimizer.hpp
    src/video_core/vk_pipeline_cache_serializer.hpp
)

target_include_directories(bachata_perf_subsystem PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_features(bachata_perf_subsystem PUBLIC cxx_std_20)

if(ANDROID AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    # Enable ARMv8.2-A + LSE hardware atomics for Snapdragon 8 Gen 2 / 8 Gen 3 / 8 Elite Gen 5
    target_compile_options(bachata_perf_subsystem PRIVATE
        -O3
        -march=armv8.2-a+lse+simd
        -ffast-math
        -fno-rtti
        -Wall
        -Wextra
    )
    target_link_libraries(bachata_perf_subsystem PUBLIC
        vulkan
        android
        log
    )
endif()
