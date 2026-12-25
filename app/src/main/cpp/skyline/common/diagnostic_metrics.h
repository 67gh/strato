// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <cstdint>

namespace skyline::diagnostics {
    // Count real frame submissions. The display's last moving-average FPS stays stale on a hang.
    // No formatting, allocation, locks or disk writes occur on the presentation path.
    inline std::atomic<std::uint64_t> presentedFrames{};
    // Cumulative native counters sampled by the diagnostic UI. They are reset at native launch and
    // never synthesize missing values: a counter remains zero until the corresponding path runs.
    inline std::atomic<std::uint64_t> pipelinesCompiled{};
    inline std::atomic<std::uint64_t> gpuAllocatedBytes{};
    inline std::atomic<std::uint64_t> guestThreads{};
}

namespace skyline::diagnostics {
    inline void ResetMetrics() noexcept {
        presentedFrames.store(0, std::memory_order_relaxed);
        pipelinesCompiled.store(0, std::memory_order_relaxed);
        gpuAllocatedBytes.store(0, std::memory_order_relaxed);
        guestThreads.store(0, std::memory_order_relaxed);
    }
    inline void GpuMemoryAllocated(std::uint64_t bytes) noexcept {
        gpuAllocatedBytes.fetch_add(bytes, std::memory_order_relaxed);
    }
    inline void GpuMemoryFreed(std::uint64_t bytes) noexcept {
        auto current{gpuAllocatedBytes.load(std::memory_order_relaxed)};
        while (current < bytes) {
            // A shutdown path can free memory after metrics were reset; never underflow.
            if (gpuAllocatedBytes.compare_exchange_weak(current, 0, std::memory_order_relaxed))
                return;
        }
        while (true) {
            auto next{current - bytes};
            if (gpuAllocatedBytes.compare_exchange_weak(current, next, std::memory_order_relaxed))
                return;
        }
    }
    inline void GuestThreadChanged(bool exited) noexcept {
        if (!exited) {
            guestThreads.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        auto current{guestThreads.load(std::memory_order_relaxed)};
        while (current > 0) {
            if (guestThreads.compare_exchange_weak(current, current - 1, std::memory_order_relaxed))
                return;
        }
    }
}
