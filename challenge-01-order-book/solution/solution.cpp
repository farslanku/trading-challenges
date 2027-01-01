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
    if (!p) {
        p = std::aligned_alloc(kAlign, bytes);
        if (!p) throw std::bad_alloc();
#if defined(__linux__) && defined(MADV_HUGEPAGE)
        madvise(p, bytes, MADV_HUGEPAGE);
#endif
    }
    // Zero (and fault in) everything now, outside any timed region.
    std::memset(p, 0, sizeof(Storage));
    return static_cast<Storage*>(p);
}

void OrderBook::release(Storage* s) {
    if (!g_spare) g_spare = s;
    else std::free(s);
}

OrderBook::OrderBook() : st_(acquire()) {}

OrderBook::~OrderBook() { release(st_); }

} // namespace hftu
