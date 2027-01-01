// Challenge 05: Ring Buffer (SPSC)
// Hot paths are inline in solution.h; this file only manages storage.

#include "solution.h"

#include <cstdlib>
#include <new>

namespace hftu {

RingBuffer::RingBuffer(size_t capacity) {
    if (capacity == 0) capacity = 1;
    void* p = std::aligned_alloc(kLine, capacity * sizeof(Slot));
    if (!p) throw std::bad_alloc();
    Slot* slots = static_cast<Slot*>(p);
    for (size_t i = 0; i < capacity; ++i) {
        std::memset(&slots[i].msg, 0, sizeof(Message));
        slots[i].seq.store(0, std::memory_order_relaxed);   // never equals position + 1
        slots[i].pad = 0;
    }
    p_slots_ = c_slots_ = slots;
    p_mask_ = c_mask_ = capacity - 1;
    p_cap_ = capacity;
    std::atomic_thread_fence(std::memory_order_release);
}

RingBuffer::~RingBuffer() { std::free(p_slots_); }

} // namespace hftu
