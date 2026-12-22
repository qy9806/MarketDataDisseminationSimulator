# Market Data Dissemination Simulator

An exchange-style market data feed in C++. The server maintains an order-level book and
broadcasts public order updates and fills over **UDP multicast**. It sends snapshots and
private fills over **TCP**.

## Server threads

The server runs **three threads** sharing one outgoing message queue protected by a
**spinlock**:

| Server thread | Role |
|---|---|
| Market-data feed listener | Reads CSV events, applies them to the order book, and enqueues updates |
| Client-request listener | Reads `SnapshotRequest`s from the client and enqueues a full snapshot of the current book |
| Sender | Drains the queue and sends each private TCP fill 1 ms before its public UDP copy |

## Client

The client reads TCP and UDP on separate threads. A private fill triggers a strategy callback.
The client skips its matching public copy by match ID and order ID.

## Build & run

Requires CMake ≥ 3.20, a C++20 compiler, and protobuf (`brew install protobuf`).

```bash
cmake -S . -B build
cmake --build build
cd build
./md_server ../data/feed_fills.csv  # terminal 1
./md_client [host]     # terminal 2: connects (default 127.0.0.1)
```

The demo replays 500 synthetic events across AAPL, MSFT, and NVDA, including bid and ask adds,
replacements, removals, and partial and full fills.

## Sample output

```text
[client] TCP private fill received, strategy callback triggered | seq=2 match_id=DEMO-M1 order_id=DEMO1 AAPL price=10000 qty=3
[client] UDP duplicate public fill skipped (already received on TCP) | seq=2 match_id=DEMO-M1 order_id=DEMO1 AAPL price=10000 qty=3
```

### Server

![Server replay output](sample/server.png)

### Client

![Client output showing private fill callbacks and skipped public duplicates](sample/client.png)
