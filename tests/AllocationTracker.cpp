#include "AllocationTracker.h"

#include <cstdlib>
#ifdef _WIN32
 #include <malloc.h>
#endif
#include <new>

namespace
{
    thread_local bool tlTracking = false;
    thread_local long tlCount = 0;

    inline void note() noexcept
    {
        if (tlTracking)
            ++tlCount;
    }

    void* allocate (std::size_t size)
    {
        note();
        if (void* p = std::malloc (size == 0 ? 1 : size))
            return p;
        throw std::bad_alloc();
    }

    void* allocateAligned (std::size_t size, std::size_t alignment)
    {
        note();
        size = (size + alignment - 1) / alignment * alignment;
       #ifdef _WIN32
        if (void* p = _aligned_malloc (size == 0 ? alignment : size, alignment))
       #else
        if (void* p = std::aligned_alloc (alignment, size == 0 ? alignment : size))
       #endif
            return p;
        throw std::bad_alloc();
    }

    void release (void* p) noexcept
    {
        if (p != nullptr)
            note();
        std::free (p);
    }

    void releaseAligned (void* p) noexcept
    {
        if (p != nullptr)
            note();
       #ifdef _WIN32
        _aligned_free (p);
       #else
        std::free (p);
       #endif
    }
}

namespace liverig::test
{
long heapOperationsOnThisThread() noexcept { return tlCount; }

ScopedAllocationCounter::ScopedAllocationCounter() noexcept
    : start (tlCount), previous (tlTracking)
{
    tlTracking = true;
}

ScopedAllocationCounter::~ScopedAllocationCounter() noexcept { tlTracking = previous; }

long ScopedAllocationCounter::count() const noexcept { return tlCount - start; }
} // namespace liverig::test

void* operator new (std::size_t n) { return allocate (n); }
void* operator new[] (std::size_t n) { return allocate (n); }
void* operator new (std::size_t n, const std::nothrow_t&) noexcept { try { return allocate (n); } catch (...) { return nullptr; } }
void* operator new[] (std::size_t n, const std::nothrow_t&) noexcept { try { return allocate (n); } catch (...) { return nullptr; } }
void* operator new (std::size_t n, std::align_val_t a) { return allocateAligned (n, (std::size_t) a); }
void* operator new[] (std::size_t n, std::align_val_t a) { return allocateAligned (n, (std::size_t) a); }

void operator delete (void* p) noexcept { release (p); }
void operator delete[] (void* p) noexcept { release (p); }
void operator delete (void* p, std::size_t) noexcept { release (p); }
void operator delete[] (void* p, std::size_t) noexcept { release (p); }
void operator delete (void* p, std::align_val_t) noexcept { releaseAligned (p); }
void operator delete[] (void* p, std::align_val_t) noexcept { releaseAligned (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept { releaseAligned (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { releaseAligned (p); }
