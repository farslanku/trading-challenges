# Challenge 05 — Ring Buffer (SPSC): version history

Live solution = `solution/solution.{h,cpp}`. Each version is snapshotted here.
Local numbers are from an Apple M4 (arm64 timer ticks, no core pinning), so they
are only useful for comparing versions, not for predicting certified cycles.

| Version | Idea | Local Solution / Tail / Steady | Certified Solution / Tail / Steady |
|---|---|---|---|
| v0-baseline | Template: `std::mutex` + `std::vector` | ~52000 / 131071 / ~3950 | not submitted |
| v1-seq-in-slot | Lock-free; 64 B slot = message + seq (one line transfer per message); cached head on producer; prefetch-for-write 4 ahead | ~210 / ~780 / 62 | pending |
