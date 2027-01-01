#pragma once
// Challenge 01: Best Price Tracker
//
// Design
//  - Prices are bounded ([1, 1'000'000]). Each side keeps a 4-level bitset
//    (64-ary) of non-empty levels. Almost every level holds 0 or 1 orders, so
//    instead of a count per price, the bottom level pairs a "present" bit
//    with a "multi" bit (>= 2 orders) in the same cache line. Only multi
//    levels touch the large per-price count array, which is rare. The whole
//    hot working set (~250 KB per side) stays in L2.
//  - The best price is cached; when the best level empties, the next best is
//    found with 4 clz/ctz instructions.
//  - Orders live in an open-addressing Robin Hood hash table (backward-shift
//    deletion, no tombstones, early exit) keyed by the full 64-bit ID. The hash keeps
//    sequential IDs adjacent (cache friendly) while folding high bits in so IDs
//    sharing low bits do not pile up.
//  - All memory is one block, zeroed in the constructor (outside the timed
//    window) so no page faults happen during operations. Blocks are recycled
//    between instances to keep setup cheap.
//  - Hot paths are defined inline here so they inline into the caller.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

#if defined(__linux__)
#include <sys/mman.h>
#endif

namespace hftu {

class OrderBook {
public:
    OrderBook();
    ~OrderBook();
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;

    // Add a new order. side: 0=buy(bid), 1=sell(ask)
    inline void add_order(uint64_t id, int side, int64_t price, int64_t quantity);

    // Cancel an order by ID. No-op if ID doesn't exist.
    inline void cancel_order(uint64_t id);

    // Return highest bid price, or 0 if no bids.
    int64_t best_bid() const { return best_bid_; }

    // Return lowest ask price, or 0 if no asks.
    int64_t best_ask() const { return best_ask_ == kNoAsk ? 0 : best_ask_; }

private:
    static constexpr uint32_t kHashBits = 21;                 // 2M slots, load <= 0.5 at 1M orders
    static constexpr uint64_t kHashSize = 1ULL << kHashBits;
    static constexpr uint64_t kHashMask = kHashSize - 1;
    static constexpr uint32_t kMaxPrice = 1'000'000;
    static constexpr uint32_t kL0Words = (kMaxPrice + 1 + 63) / 64;  // 15626
    static constexpr uint32_t kL1Words = (kL0Words + 63) / 64;      // 245
    static constexpr uint32_t kL2Words = (kL1Words + 63) / 64;      // 4
    static constexpr int64_t kNoAsk = INT64_MAX;

    struct Slot {
        uint64_t key;
        uint32_t val;   // (price << 1) | side; 0 = empty (price >= 1)
        uint32_t pad;
    };

    struct Leaf {
        uint64_t present;   // level has >= 1 order
        uint64_t multi;     // level has >= 2 orders; exact count in Counts
    };

    struct Side {
        uint64_t l3;
        uint64_t l2[kL2Words];
        uint64_t l1[kL1Words];
        Leaf l0[kL0Words];
    };

    struct Counts {
        uint32_t cnt[kL0Words * 64];  // valid only where multi bit is set
    };

    struct Storage {
        Slot slots[kHashSize];
        Counts counts[2];   // never needs zeroing: written on the 1 -> 2 transition
        Side side[2];
    };

    static uint64_t home(uint64_t id) {
        return (id ^ (id >> kHashBits) ^ (id >> (2 * kHashBits))) & kHashMask;
    }

    static void set_upper(Side& s, uint32_t p) {
        s.l1[p >> 12] |= 1ULL << ((p >> 6) & 63);
        s.l2[p >> 18] |= 1ULL << ((p >> 12) & 63);
        s.l3 |= 1ULL << (p >> 18);
    }

    static void clear_upper(Side& s, uint32_t p) {
        if ((s.l1[p >> 12] &= ~(1ULL << ((p >> 6) & 63))) != 0) return;
        if ((s.l2[p >> 18] &= ~(1ULL << ((p >> 12) & 63))) != 0) return;
        s.l3 &= ~(1ULL << (p >> 18));
    }

    static int64_t highest(const Side& s) {
        if (!s.l3) return 0;
        uint32_t i = 63 - __builtin_clzll(s.l3);
        i = (i << 6) | (63 - __builtin_clzll(s.l2[i]));
        i = (i << 6) | (63 - __builtin_clzll(s.l1[i]));
        return (int64_t)((i << 6) | (63 - __builtin_clzll(s.l0[i].present)));
    }

    static int64_t lowest(const Side& s) {
        if (!s.l3) return kNoAsk;
        uint32_t i = __builtin_ctzll(s.l3);
        i = (i << 6) | __builtin_ctzll(s.l2[i]);
        i = (i << 6) | __builtin_ctzll(s.l1[i]);
        return (int64_t)((i << 6) | __builtin_ctzll(s.l0[i].present));
    }

    Storage* st_;
    int64_t best_bid_ = 0;
    int64_t best_ask_ = kNoAsk;

    static Storage* acquire();
    static void release(Storage*);
};

inline void OrderBook::add_order(uint64_t id, int side, int64_t price, int64_t /*quantity*/) {
    // Robin Hood insert: entries stay ordered by probe distance, which lets
    // lookups and deletions stop early.
    Slot* slots = st_->slots;
    uint64_t i = home(id);
    Slot cur{id, ((uint32_t)price << 1) | (uint32_t)side, 0};
    uint64_t d = 0;
    while (slots[i].val != 0) {
        const uint64_t sd = (i - home(slots[i].key)) & kHashMask;
        if (sd < d) {
            Slot t = slots[i];
            slots[i] = cur;
            cur = t;
            d = sd;
        }
        i = (i + 1) & kHashMask;
        ++d;
    }
    slots[i] = cur;

    const uint32_t p = (uint32_t)price;
    Side& s = st_->side[side];
    Leaf& leaf = s.l0[p >> 6];
    const uint64_t bit = 1ULL << (p & 63);
    if (!(leaf.present & bit)) {
        leaf.present |= bit;
        set_upper(s, p);   // unconditional ORs: cheaper than a mispredict
    } else if (!(leaf.multi & bit)) {
        leaf.multi |= bit;
        st_->counts[side].cnt[p] = 2;
    } else {
        ++st_->counts[side].cnt[p];
    }

    if (side == 0) {
        if (price > best_bid_) best_bid_ = price;
    } else {
        if (price < best_ask_) best_ask_ = price;
    }
}

inline void OrderBook::cancel_order(uint64_t id) {
    Slot* slots = st_->slots;
    uint64_t i = home(id);
    uint32_t val;
    for (uint64_t d = 0;; ++d) {
        val = slots[i].val;
        if (val == 0) return;                                          // not found
        if (slots[i].key == id) break;
        if (((i - home(slots[i].key)) & kHashMask) < d) return;        // passed where it would be
        i = (i + 1) & kHashMask;
    }

    // Backward-shift deletion: pull the following entries back one slot,
    // stopping at an empty slot or at an entry already in its home slot.
    for (;;) {
        const uint64_t j = (i + 1) & kHashMask;
        if (slots[j].val == 0 || home(slots[j].key) == j) break;
        slots[i] = slots[j];
        i = j;
    }
    slots[i].val = 0;

    const uint32_t side = val & 1;
    const uint32_t price = val >> 1;
    Side& s = st_->side[side];
    Leaf& leaf = s.l0[price >> 6];
    const uint64_t bit = 1ULL << (price & 63);
    if (leaf.multi & bit) {
        if (--st_->counts[side].cnt[price] == 1) leaf.multi &= ~bit;
        return;
    }
    if ((leaf.present &= ~bit) == 0) clear_upper(s, price);
    if (side == 0) {
        if ((int64_t)price == best_bid_) best_bid_ = highest(s);
    } else {
        if ((int64_t)price == best_ask_) best_ask_ = lowest(s);
    }
}

} // namespace hftu
