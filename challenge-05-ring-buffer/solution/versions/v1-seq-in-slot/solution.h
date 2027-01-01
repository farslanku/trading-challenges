#pragma once
// Challenge 05: Ring Buffer (SPSC)
//
// Design (what costs time here is moving cache lines between the two cores)
//  - Each slot is exactly one 64-byte cache line: the 48-byte message plus an
//    8-byte sequence number. The producer writes the message, then publishes
//    it by storing seq = position + 1 (release). The consumer polls the seq of
//    the slot it wants (acquire). Message and "it's ready" flag arrive in the
//    SAME line, so each message costs one core-to-core line transfer. A
//    classic head/tail ring costs two (the tail index line + the data line).
//  - seq values only grow (position + 1), so a slot left over from the
//    previous lap can never look ready. No field of the message is used as a
//    flag, so every value of every field round-trips unchanged.
//  - The producer only needs the consumer's head to know the ring is full.
//    It keeps a private copy and re-reads the shared one only when that copy
//    says "full", so the head line almost never moves between cores.
//  - Producer state, consumer state and the published head each live on
//    their own cache line (no false sharing).
//  - The producer prefetches-for-write a slot a few positions ahead, so the
//    line is already owned when a burst reaches it and push() returns sooner.
//  - push/pop are inline in this header so they inline into the caller.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hftu {

// 48-byte market data message — realistic size, not power-of-2 aligned.
struct Message {
    uint64_t timestamp;   // 8
    uint32_t symbol_id;   // 4
    uint16_t side;        // 2
    uint16_t flags;       // 2
    int64_t  price;       // 8
    int64_t  quantity;    // 8
    int64_t  order_id;   // 8
    uint64_t sequence;    // 8
};                        // 48 bytes total

class RingBuffer {
public:
    // Capacity is always a power of 2.
    explicit RingBuffer(size_t capacity);
    ~RingBuffer();
    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    // Push a message (producer thread). Returns false if full.
    inline bool push(const Message& msg);

    // Pop a message into out (consumer thread). Returns false if empty.
    inline bool pop(Message& out);

    // Number of elements currently stored.
    size_t size() const {
        const uint64_t h = head_pub_.load(std::memory_order_acquire);
        const uint64_t t = tail_pub_.load(std::memory_order_acquire);
        return t > h ? static_cast<size_t>(t - h) : 0;
    }

private:
    static constexpr size_t kLine = 64;
    static constexpr uint64_t kPrefetchAhead = 4;

    struct alignas(kLine) Slot {
        Message msg;                    // 48
        std::atomic<uint64_t> seq;      // position + 1 once written
        uint64_t pad;
    };
    static_assert(sizeof(Slot) == kLine, "one slot = one cache line");

    // Producer-private line.
    alignas(kLine) Slot* p_slots_;
    uint64_t p_mask_;
    uint64_t p_cap_;
    uint64_t tail_ = 0;          // next position to write
    uint64_t head_cache_ = 0;    // last seen consumer head

    // Consumer-private line.
    alignas(kLine) Slot* c_slots_;
    uint64_t c_mask_;
    uint64_t head_ = 0;          // next position to read

    // Shared lines: written by one side, read by the other only when needed.
    alignas(kLine) std::atomic<uint64_t> head_pub_{0};   // consumer -> producer
    alignas(kLine) std::atomic<uint64_t> tail_pub_{0};   // only for size()
    char pad_[kLine - sizeof(std::atomic<uint64_t>)];
};

inline bool RingBuffer::push(const Message& msg) {
    const uint64_t t = tail_;
    if (t - head_cache_ >= p_cap_) {
        head_cache_ = head_pub_.load(std::memory_order_acquire);
        if (t - head_cache_ >= p_cap_) return false;   // really full
    }
    Slot& s = p_slots_[t & p_mask_];
    std::memcpy(&s.msg, &msg, sizeof(Message));
    s.seq.store(t + 1, std::memory_order_release);     // publish
    tail_ = t + 1;
    tail_pub_.store(t + 1, std::memory_order_relaxed);  // producer-owned line, no transfer
    __builtin_prefetch(&p_slots_[(t + kPrefetchAhead) & p_mask_], 1, 3);
    return true;
}

inline bool RingBuffer::pop(Message& out) {
    const uint64_t h = head_;
    Slot& s = c_slots_[h & c_mask_];
    if (s.seq.load(std::memory_order_acquire) != h + 1) return false;   // empty
    std::memcpy(&out, &s.msg, sizeof(Message));
    head_ = h + 1;
    head_pub_.store(h + 1, std::memory_order_release);  // slot may now be reused
    return true;
}

} // namespace hftu
