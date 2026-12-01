#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace liverig
{

/** Hands immutable snapshots from a control thread to the real-time thread
    without locks, allocation or deallocation on the real-time side.

    Control thread (one thread, normally the message thread):
        publish()        - allocate a new snapshot and offer it.
        collectGarbage() - delete snapshots the audio thread has finished with.

    Real-time thread (one thread):
        acquire()        - adopt the newest offered snapshot (if any) and return
                           the snapshot to use for this block.

    The audio thread never frees memory: superseded snapshots go into a fixed
    SPSC "retired" ring which the control thread drains. If the ring is full
    the audio thread simply keeps its current snapshot until there is room,
    so a stalled control thread delays updates but can never cause unbounded
    work or allocation on the audio thread.

    The destructor must only run when the audio thread can no longer call
    acquire() (i.e. after the device callback has been removed). */
template <typename T, std::size_t RetireCapacity = 32>
class RtExchange
{
    static_assert (RetireCapacity > 0);

public:
    explicit RtExchange (std::unique_ptr<T> initial)
        : current (initial.release())
    {
    }

    ~RtExchange()
    {
        delete pending.exchange (nullptr);
        collectGarbage();
        delete current;
    }

    RtExchange (const RtExchange&) = delete;
    RtExchange& operator= (const RtExchange&) = delete;

    //==========================================================================
    // Control thread

    void publish (std::unique_ptr<T> next)
    {
        // If an earlier snapshot was never picked up, the audio thread never
        // saw it, so we own it and can delete it here.
        delete pending.exchange (next.release(), std::memory_order_acq_rel);
    }

    /** Deletes retired snapshots. Returns how many were freed. */
    int collectGarbage()
    {
        int freed = 0;
        auto r = readIndex.load (std::memory_order_relaxed);
        const auto w = writeIndex.load (std::memory_order_acquire);

        while (r != w)
        {
            auto& slot = retired[(size_t) (r % (std::uint32_t) RetireCapacity)];
            delete slot;
            slot = nullptr;
            ++r;
            ++freed;
        }

        readIndex.store (r, std::memory_order_release);
        return freed;
    }

    bool hasPending() const noexcept { return pending.load (std::memory_order_acquire) != nullptr; }

    //==========================================================================
    // Real-time thread

    const T& acquire() noexcept
    {
        if (pending.load (std::memory_order_relaxed) != nullptr)
        {
            const auto w = writeIndex.load (std::memory_order_relaxed);
            const auto r = readIndex.load (std::memory_order_acquire);

            if (w - r < (std::uint32_t) RetireCapacity)
            {
                if (T* next = pending.exchange (nullptr, std::memory_order_acq_rel))
                {
                    retired[(size_t) (w % (std::uint32_t) RetireCapacity)] = current;
                    writeIndex.store (w + 1, std::memory_order_release);
                    current = next;
                }
            }
        }

        return *current;
    }

private:
    std::atomic<T*> pending { nullptr };
    T* current = nullptr; // owned by the real-time thread while running

    std::array<T*, RetireCapacity> retired {};
    std::atomic<std::uint32_t> writeIndex { 0 }; // written by RT thread
    std::atomic<std::uint32_t> readIndex  { 0 }; // written by control thread
};

} // namespace liverig
