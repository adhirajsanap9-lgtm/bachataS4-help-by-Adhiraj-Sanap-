# Bachata S4 — v0.2.8 Performance & 12 GB RAM Optimization Modules
**Contributed by:** Adhiraj Sanap (`@adhirajsanap9-lgtm`)  
**Target Architecture:** ARM64 Android (`shadPS4` + `FEXCore` + Adreno/Turnip Vulkan)

---

### 🎯 Core Focus: Solving the 12 GB RAM Wall & Boosting Raw FPS
On 12 GB RAM Android flagships, the OS and background services consume 4.5–6 GB, leaving ~6–7.5 GB for PS4 emulation. Heavy AAA titles (**God of War (2018)**, **Resident Evil Village**, **The Last of Us Remastered**) frequently trigger Android's Low Memory Killer (LMK) or suffer from VRAM duplication and spinlock throttling.

These modular C++20 / Vulkan 1.3 / Android NDK files provide **raw native performance optimizations** (no frame generation):
1. **Zero-Copy Adreno UMA Memory Budgeting:** Maps PS4 Garlic/Onion pools directly onto unified LPDDR5X heaps without duplicate CPU staging buffers, paired with a lock-free `/proc/meminfo` pressure watchdog.
2. **LRU Texture Cache & Dynamic `minLod` Clamping:** Automatically trims cold textures before LMK hits and reduces high-res environment map bandwidth while keeping 2D UI sharp.
3. **FEXCore ARM64 Spinlock Yielding & Bounded JIT Cache:** Replaces x86 `PAUSE` busy-loops with native ARM64 `yield` / `wfe` instructions to stop thermal throttling and caps JIT code cache growth.
4. **Vulkan Linear Frame Arenas & TBDR Synchronization:** Cuts *RE Engine* descriptor/command pool fragmentation with O(1) per-frame resets.
5. **Native Android JNI Bridge (`onTrimMemory` + ADPF):** Connects Android's native memory callbacks and `APerformanceHintManager` directly to C++.

---

### 📱 Target Hardware & Available Test Bench
All modules are designed to follow `shadps4-arm64` C++20 style guidelines and are ready for real-world telemetry testing across three Snapdragon generations:
* **Samsung Galaxy S24 Ultra** — Snapdragon 8 Gen 3 (Adreno 750) | **12 GB RAM**
* **Samsung Galaxy Z Fold 8** — Snapdragon 8 Elite Gen 5 (Oryon) | **12 GB RAM**
* **OnePlus 11 5G** — Snapdragon 8 Gen 2 (Adreno 740) | **16 GB RAM**

---

### 📂 Repository Structure
* `src/video_core/` — Adreno UMA memory allocator, LRU texture cache, and Vulkan frame arenas
* `src/core/` — ARM64 spinlock yielder, bounded FEX JIT cache, and subsystem orchestrator
* `android/` — Native `ComponentCallbacks2` & ADPF JNI bridge
