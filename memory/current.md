# Current context

Last reviewed: 2026-09-19

## Current implementation state

The last recorded audit in `../AGENTS.md` is dated 2026-08-13. Track A phases 0 through 3 are substantially implemented: order-book and CSV replay, snapshot-then-delta dissemination, and a client-initiated snapshot request round trip.

## Known gaps

- No test suite exists.
- The server sends public updates over UDP and can send a private fill over TCP 1 ms before
  broadcasting it. The client reads both channels and reconciles fills by match and order ID.
  Replay `data/feed_fills.csv` to exercise both paths with synthetic fills.
- `.Codex/DESIGN.md` is stale and still describes parts of the applications as stubs.
- The implementation uses a spin-lock-protected MPSC queue, while the design target describes a lock-free SPSC ring buffer.
- The order book carries order-level records with order IDs. Do not describe it as L2 or MBP without reconciling that mismatch.

## Next action

Verify the code against the design docs before choosing the next roadmap item. A focused test suite and design-document reconciliation are the clearest immediate gaps.
