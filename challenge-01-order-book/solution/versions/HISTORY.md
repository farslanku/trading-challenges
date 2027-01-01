# Challenge 01: solution history

`solution/solution.h` and `solution/solution.cpp` are the live submission.
Each folder here is a frozen copy of one version (not compiled).
Local times are from an Apple M4, whose timer ticks at 1 GHz, so the figure is ns/op, not cycles.
Certified scores are x86 cycles/op from hftuniversity.com.

| Version | Commit | Idea | Local (ns/op) | Certified: Solution / Monotonic / CancelHeavy |
|---|---|---|---|---|
| v0-baseline | 8addf07 | Template: `std::map` levels + `std::unordered_map` orders | 97.7 | not submitted |
| v1-flat-arrays | 245e7a1 | Per-price count arrays + 4-level bitset, linear-probing hash, inlined hot path | 7.8 | 68 / 15 / 83 |
| v2-present-multi-bitsets | a83019d | Replace 8 MB count array with present/multi bits (counts only for levels with 2+ orders) | 8.0 | 59 / 14 / 79 |
| v3-robin-hood | (this commit) | Robin Hood hashing: delete scan stops at first entry in its home slot instead of scanning to an empty slot | 5.7 | pending |

## Notes

- **v1 → v2:** the 8 MB random-access count array missed cache on the server. The gain was smaller than predicted (68 → 59).
- **v2 → v3:** the per-workload breakdown showed cancels costing ~150 cycles. Cause: with sequential IDs every entry sits in its home slot, so the occupied run is long and linear-probing backward-shift deletion scanned all of it. Robin Hood ordering allows an early stop.
