# AGENTS.md

This file provides guidance to Codex (Codex.ai/code) when working with code in this repository.

Before planning or implementation, read `memory/README.md` and `memory/current.md`. Read `memory/decisions.md` for architecture or resume-claim work. Update project memory only when work changes an active gap, durable decision, or next action.

## How to explain things here

Answer with as few words as possible: clean, precise, to the point. Don't over-explain, don't
volunteer information not asked for, don't be verbose. If a question fits the shape **answer, then
why** — give exactly that and stop.

## What this project is

A **C++ Market Data Dissemination Simulator** — a low-latency systems project that simulates how
an exchange broadcasts market data to subscribers over raw TCP. It is deliberately the newest,
most serious low-latency C++ work in Vincent's portfolio, built for a quant/HFT job search (the
parent directory `../` holds that job-search context). **Every feature is built toward a
defensible resume bullet** — if a design choice can't be explained cold in an interview, it
doesn't belong. Prefer depth over breadth.

## The design docs are the source of truth

Before implementing anything, read the design hub and the relevant layer doc. They carry the
architecture, the rationale, and a "Design decisions (be ready to defend these)" section per layer
— which is the whole point of the project.

- **`.Codex/DESIGN.md`** — hub: the two-channel mental model, the layer↔code map, file tree, roadmap.
- **`.Codex/design/*.md`** — per-layer detail (`architecture`, `layer-1-protocol`,
  `layer-2-transport`, `layer-3-framing`, `layer-4-apps`, `order-book`, `concurrency`, `roadmap`).

Keep these docs in sync when you change the corresponding code.

## Build & run

```bash
cmake -S . -B build            # configure (Release by default); re-run after CMakeLists changes
cmake --build build            # build md_common, md_server, md_client
./build/md_server              # terminal 1: listens on port 9001
./build/md_client [host]       # terminal 2: connects (default 127.0.0.1)
```

- **Toolchain:** Apple clang 17 (C++20), CMake ≥3.20, protobuf 35.1 (`brew install protobuf`).
- No test suite yet. When adding one, wire it into CMake/CTest and document the single-test command here.
- `compile_commands.json` is symlinked to repo root for clangd; regenerate by re-running `cmake -S . -B build`.
- The generated `market_data.pb.{h,cc}` land in `build/` (gitignored) — never edit or commit them;
  edit `proto_buff_schemas/market_data.proto` and rebuild.

## Architecture (the big picture)

This models **Channel 2 (market-data feed) only** — a one-to-many, read-only broadcast. Channel 1
(order entry / matching engine) is *not* built; its effects are replayed from a recorded CSV feed
(`data/feed_big.csv`) rather than generated live. The subscriber can only **mirror** the book and
request a re-snapshot, never send orders on this channel.
(Full explanation: `.Codex/design/architecture.md`.)

The code is **5 layers, bottom-up (how bytes flow)**, all sharing one static lib `md_common`:

1. **Protocol** — `proto_buff_schemas/market_data.proto`: `Order`, `MarketAction` (ADD / REMOVE /
   REPLACE), `InstrumentBook`, `Snapshot`, `SnapshotRequest`, all wrapped in a `MarketInfo` oneof
   envelope so one stream carries both snapshots and deltas. A **single monotonic `seq`** counter
   (server-global, not per-instrument) orders the stream.
2. **Transport** — `src/common/tcp_socket.{h,cpp}`: RAII raw-TCP wrapper. `send_all`/`recv_all`
   loop until exactly N bytes move (TCP short reads/writes); `TCP_NODELAY` set to kill Nagle.
3. **Framing** — `src/common/framing.{h,cpp}`: the entire app protocol = **4-byte big-endian
   length prefix + protobuf payload**. This is the layer gRPC would have owned — we own it instead.
4. **Book & feed** — `src/common/orderbook.{h,cpp}` (`Orderbook` = `std::map` of price →
   FIFO `std::list` of `OrderPtr`, per side; `OrderBookManager` owns one per instrument) and
   `src/common/feed_reader.{h,cpp}` (CSV row → `FeedEvent`).
5. **Apps** — `src/server/main.cpp` (publisher: seeds the book, accepts one subscriber, then runs
   three threads — `market_data_feed_listener`, `client_request_listener`, `sender` — with
   `event_handler` applying feed events and `translate` building wire messages) and
   `src/client/main.cpp` + `parse_event.{h,cpp}` (subscriber: dispatches on `MarketInfo::body_case()`,
   periodically sends a `SnapshotRequest` back up the same socket).

`md_server` and `md_client` both link `md_common` — one wire contract, two consumers.

**Note the book is order-level, not aggregated:** `InstrumentBook` carries `repeated Order` with
real `order_id`s, so the feed is closer to MBO/L3 than the anonymized L2 the design docs describe.
Reconcile this before claiming "L2/MBP" in an interview.

## Non-negotiable design constraints

- **Raw TCP + protobuf. NOT gRPC.** gRPC would hide the socket, framing, and threading — which are
  the exact low-latency skills this project exists to demonstrate. protobuf = serialization;
  transport is our own raw sockets. Transport is kept swappable (UDP is a planned v2).
- **Hot-path discipline:** no `double` — prices are fixed-point integer ticks. *Target:* no
  allocations and no locks in the steady-state publish loop. **Not met today** — the book holds
  `std::shared_ptr<Order>` in `std::list`/`std::map` keyed by `std::string` ids, so the apply path
  allocates. Treat this as the standing debt, not as a description of the code.
- **Concurrency model — read this before claiming anything about it.** The *design target* is a
  single writer owning the authoritative book handing off to the publisher over a **lock-free SPSC
  ring buffer**. **What is actually built is neither lock-free nor SPSC:** three threads share a
  `std::queue<wire::MarketInfo>` guarded by `SpinLock` (`src/server/spin_lock.h`, an
  `atomic_flag` test-and-set), with **two producers** (`market_data_feed_listener`,
  `client_request_listener`) and one consumer (`sender`) — i.e. a lock-based MPSC queue.
  Either close the gap or describe it accurately; do not let the SPSC claim reach a resume bullet
  while the spin lock is in place. Do not build a fully concurrent lock-free book.
  (Design intent: `.Codex/design/concurrency.md`.)
- **Latency is reported as the tail (P99 / P99.9), never the mean.**

## Current state & roadmap

**Verify state from the code, not from prose — this section and `.Codex/design/*.md` have both
gone stale before.** As of the last audit (2026-08-13), Track A phases 0–3 are substantially built:
order book + CSV feed replay, snapshot-then-deltas dissemination, and a client-initiated
`SnapshotRequest` round trip all exist and compile. `.Codex/DESIGN.md` still says "Phase 1 next"
and marks the apps as stubs — **that hub is out of date and needs a pass.**

Still genuinely absent: a test suite, and all of Track B (lock-free SPSC, serialization bake-off,
UDP + gap recovery, cache warming, the P99/P99.9 benchmark harness). Full phase plan and deferred
scope: `.Codex/design/roadmap.md`.
