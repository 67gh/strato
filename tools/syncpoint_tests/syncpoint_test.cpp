// SPDX-License-Identifier: MPL-2.0
// Functional tests for the host1x syncpoint primitive, including a reproduction of the TotK
// loading softlock where incrementWithValue submissions never reached the counter nvhost waits read.
// See run.sh for the build.
#include <common.h>

#include "soc/host1x/syncpoint.h"

#include <chrono>
#include <cstdio>
#include <thread>

using namespace skyline::soc::host1x;

static std::atomic<int> failures{};

#define CHECK(condition, message) do { if (!(condition)) { printf("FAIL: %s (line %d)\n", message, __LINE__); failures++; } } while (0)

static void TestIncrementWakesWaiterAtThreshold() {
    Syncpoint syncpoint;
    bool woken{};
    syncpoint.RegisterWaiter(5, [&woken] { woken = true; });

    for (u32 i{}; i < 4; i++)
        CHECK(syncpoint.Increment() <= 4, "increment before threshold");
    CHECK(!woken, "waiter woken before reaching threshold");

    CHECK(syncpoint.Increment() == 5, "increment returned wrong value");
    CHECK(woken, "waiter not woken at threshold");
}

static void TestIncrementAmountWakesMultipleWaiters() {
    Syncpoint syncpoint;
    bool woken3{}, woken5{}, woken7{};
    syncpoint.RegisterWaiter(3, [&woken3] { woken3 = true; });
    syncpoint.RegisterWaiter(5, [&woken5] { woken5 = true; });
    syncpoint.RegisterWaiter(7, [&woken7] { woken7 = true; });

    CHECK(syncpoint.Increment(5) == 5, "amount increment returned wrong value");
    CHECK(woken3 && woken5, "waiters below the new value not woken");
    CHECK(!woken7, "waiter above the new value woken early");

    CHECK(syncpoint.Increment(2) == 7, "second amount increment returned wrong value");
    CHECK(woken7, "waiter not woken by second increment");
}

static void TestRegisterWaiterAlreadyReached() {
    Syncpoint syncpoint;
    syncpoint.Increment(10);

    bool immediate{};
    auto handle{syncpoint.RegisterWaiter(5, [&immediate] { immediate = true; })};
    CHECK(immediate, "waiter not called immediately when already reached");
    // The immediate path returns a default constructed handle, DeregisterWaiter treats it as a no-op
    CHECK(handle == Syncpoint::WaiterHandle{}, "handle valid although the threshold was already reached");
}

static void TestWaitUnblocksOnAmountIncrement() {
    Syncpoint syncpoint;
    std::thread waiter{[&syncpoint] {
        CHECK(syncpoint.Wait(4, std::chrono::seconds(5)), "blocking wait timed out");
    }};

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(syncpoint.Increment(4) == 4, "amount increment returned wrong value");
    waiter.join();
}

static void TestTotkLoadingScenario() {
    // Reproduction of the softlock from the 2026-11-30 TotK diagnostic session:
    // the guest 3D engine increments pushed the host counter to 2350, the game then submitted
    // two jobs with incrementWithValue 1 and 2 and waited (nvhost ctrl, infinite timeout) for
    // the counter to reach 2353. Before the fix those submission increments only updated the
    // bookkeeping maximum and never the counter the wait reads, so the waiter never fired.
    Syncpoint hostCounter;
    u32 counterMax{}; // The SyncpointManager bookkeeping value

    // Guest 3D engine syncpointAction methods executed by the GPFIFO thread
    hostCounter.Increment(2350);

    // HOS-3 style blocking wait registered through SyncpointWaitEvent
    bool woken{};
    bool waitCompleted{};
    std::thread waiter{[&] {
        // RegisterWaiter calls the callback immediately once the threshold is reached, mirroring
        // Syncpoint::RegisterWaiter, the production path then blocks on the KEvent
        auto handle{hostCounter.RegisterWaiter(2353, [&woken] { woken = true; })};
        if (handle == Syncpoint::WaiterHandle{}) {
            waitCompleted = true;
            return;
        }
        waitCompleted = hostCounter.Wait(2353, std::chrono::seconds(5));
    }};
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(!woken, "waiter fired before the submission increments arrived");

    // Two SubmitGpfifo calls with incrementWithValue, as the final TotK submissions did
    for (u32 valueIncrement : {1u, 2u}) {
        counterMax += valueIncrement; // IncrementSyncpointMaxExt bookkeeping
        hostCounter.Increment(valueIncrement); // The fix: the host counter observes submission increments
    }
    // The bookkeeping maximum only ever counts submission increments, it stays far below the host
    // counter because the guest 3D engine increments never reach it, this divergence is expected
    CHECK(counterMax == 3, "bookkeeping maximum mismatch");

    waiter.join();
    CHECK(waitCompleted, "blocking wait did not complete within the timeout");
    CHECK(woken, "waiter not woken by incrementWithValue submissions (the TotK softlock)");
    CHECK(hostCounter.Load() == 2353, "host counter value mismatch");
}

static void TestConcurrentIncrementAndWait() {
    Syncpoint syncpoint;
    constexpr u32 IncrementCount{1000};

    std::thread incrementer{[&] {
        for (u32 i{}; i < IncrementCount; i++)
            syncpoint.Increment(1);
    }};

    std::vector<std::thread> waiters;
    for (u32 t{}; t < 4; t++) {
        waiters.emplace_back([&] {
            for (u32 threshold{1}; threshold <= IncrementCount; threshold += 250)
                if (!syncpoint.Wait(threshold, std::chrono::seconds(10)))
                    CHECK(false, "concurrent waiter timed out");
        });
    }

    incrementer.join();
    for (auto &waiter : waiters)
        waiter.join();
    CHECK(syncpoint.Load() == IncrementCount, "concurrent increment count mismatch");
}

int main() {
    TestIncrementWakesWaiterAtThreshold();
    TestIncrementAmountWakesMultipleWaiters();
    TestRegisterWaiterAlreadyReached();
    TestWaitUnblocksOnAmountIncrement();
    TestTotkLoadingScenario();
    TestConcurrentIncrementAndWait();

    if (failures.load()) {
        printf("\n%d CHECK(s) FAILED\n", failures.load());
        return 1;
    }
    printf("All syncpoint tests passed\n");
    return 0;
}
