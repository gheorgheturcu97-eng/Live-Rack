#pragma once

#include <atomic>

// TEST-ONLY: counts heap allocations/deallocations made on the current thread
// while tracking is enabled. Global operator new/delete are replaced in
// AllocationTracker.cpp (linked into the test binary only).

namespace liverig::test
{

long heapOperationsOnThisThread() noexcept;

class ScopedAllocationCounter
{
public:
    ScopedAllocationCounter() noexcept;
    ~ScopedAllocationCounter() noexcept;

    long count() const noexcept;

private:
    long start;
    bool previous;
};

} // namespace liverig::test
