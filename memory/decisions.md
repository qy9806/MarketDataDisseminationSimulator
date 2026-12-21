# Decisions

## Existing architectural constraints

- Use raw TCP with protobuf. Do not replace the transport with gRPC.
- Use fixed-point integer ticks for prices.
- Report tail latency, including P99 or P99.9, rather than only the mean.
- Keep resume claims aligned with implemented and measured behavior.
- Treat the lock-free SPSC queue as a target until the code implements and verifies it.

The detailed rationale remains in `../.Codex/DESIGN.md` and `../.Codex/design/`.
