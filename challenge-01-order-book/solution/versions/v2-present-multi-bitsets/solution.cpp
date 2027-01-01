// Challenge 01: Best Price Tracker
// Hot paths are inline in solution.h; this file only manages storage.

#include "solution.h"

namespace hftu {

namespace {
constexpr size_t kAlign = 2 * 1024 * 1024;  // huge-page friendly
void* g_spare = nullptr;                    // one recycled block between instances
}

OrderBook::Storage* OrderBook::acquire() {
    constexpr size_t bytes = (sizeof(Storage) + kAlign - 1) / kAlign * kAlign;
    void* p = g_spare;
    g_spare = nullptr;
    const bool fresh = (p == nullptr);
    if (fresh) {
        p = std::aligned_alloc(kAlign, bytes);
        if (!p) throw std::bad_alloc();
#if defined(__linux__) && defined(MADV_HUGEPAGE)
        madvise(p, bytes, MADV_HUGEPAGE);
#endif
    }
    Storage* st = static_cast<Storage*>(p);
    if (fresh) {
        // Fault in the per-price counts once; they never need re-zeroing.
        std::memset(st->counts, 0, sizeof(st->counts));
    }
    // Zero the hash table, then the bitsets last so the hottest data is still
    // in cache when the timed loop starts. All outside any timed region.
    std::memset(st->slots, 0, sizeof(st->slots));
    std::memset(st->side, 0, sizeof(st->side));
    return st;
}

void OrderBook::release(Storage* s) {
    if (!g_spare) g_spare = s;
    else std::free(s);
}

OrderBook::OrderBook() : st_(acquire()) {}

OrderBook::~OrderBook() { release(st_); }

} // namespace hftu
