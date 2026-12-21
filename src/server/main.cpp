/*
Phase 3: consume the CSV feed into the authoritative book AND disseminate it
over three threads that share one queue (guarded by one spin lock):
  MarketDataFeedListener : CSV -> book -> MarketInfo(action)  [producer]
  ClientRequestListener  : SnapshotRequest -> MarketInfo(snapshot) [producer]
  Sender                 : drain queue -> wire  [sole socket writer / consumer]
main() only seeds the book, accepts the client, and spawns/joins the threads.
 */

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <queue>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

#include "client_request_listener.h"
#include "event_hanlder.h"
#include "market_data.pb.h"
#include "market_data_feed_listener.h"
#include "orderbook.h"
#include "sender.h"
#include "spin_lock.h"
#include "tcp_socket.h"
#include "translate.h"
#include "udp_socket.h"

namespace {
namespace wire = MarketDataDisseminationProtoBuff; // generated protobuf types
constexpr uint16_t kPort = 9001;
constexpr uint16_t udpPort = 9002;
constexpr std::string udp_broadcast_address = "239.255.0.1";

std::unordered_map<InstrumentId, Instrument> make_instruments() {
    return {
        {"AAPL", Instrument{"AAPL", "AAPL", 10}},
        {"MSFT", Instrument{"MSFT", "MSFT", 10}},
        {"NVDA", Instrument{"NVDA", "NVDA", 10}},
    };
}

} // namespace

int main(int argc, char **argv) {
    // Relative to the binary's working dir: run from build/ so ../ is the repo root.
    const std::string feed_path = (argc > 1) ? argv[1] : "../data/feed_big.csv";

    auto instruments = make_instruments();
    OrderBookManager manager;
    std::queue<wire::MarketInfo> info_queue;
    std::atomic_int32_t info_queue_size{};
    SpinLock spin_lock{};
    uint64_t seq = 0;

    std::ifstream feed(feed_path);
    if (!feed) {
        std::cerr << "[server] cannot open feed " << feed_path << "\n";
        return EXIT_FAILURE;
    }

    /*
    1. Seed: replay the first few events into the book before anyone connects
       (the "market already running"). Same open file -- the feed thread
       resumes streaming from here.
     */
    constexpr int kSeedLines = 5;
    for (int i = 0; i < kSeedLines; ++i) {
        auto feed_event = EventHandler::next_event(feed);
        if (!feed_event)
            break;
        EventHandler::apply_event(manager, instruments, *feed_event);
    }
    std::cout << "[server] seeded order book" << std::endl;

    // 2. Wait for one subscriber.
    networkFrame::TcpSocket listening_socket = networkFrame::TcpSocket::listen_on(kPort);
    std::cout << "[server] listening on " << kPort << ", waiting for client...\n";
    networkFrame::TcpSocket connection_socket = listening_socket.accept();
    std::cout << "[server] client connected\n";

    // 2.5 opeing up udp socket
    auto udp_publisher = networkFrame::UdpSocket::publisher(udp_broadcast_address, udpPort);

    // 3. Queue the initial full Snapshot (single-threaded here -- no lock yet).
    {
        wire::MarketInfo info;
        *info.mutable_snapshot() = Translate::build_snapshot(seq, manager);
        info_queue.push(std::move(info));
        info_queue_size++;
    }

    /*
    4. Spawn the three threads. `running` lets main tell the sender to stop
       once the producers are done and the queue has drained.
     */
    std::atomic<bool> running{true};

    const auto start = std::chrono::steady_clock::now();
    std::thread sender_thread([&] {
        Sender::run(connection_socket, udp_publisher, info_queue, spin_lock, running,
                    info_queue_size);
    });

    std::thread feed_thread([&] {
        MarketDataFeedListener::run(feed, manager, instruments, info_queue, spin_lock, seq,
                                    info_queue_size);
    });

    std::thread request_thread([&] {
        ClientRequestListener::run(connection_socket, manager, info_queue, spin_lock, seq,
                                   info_queue_size);
    });

    /*
    5. The feed drives the lifetime: when it exhausts, wind everything down.
       Drain BEFORE deafening: while the sender flushes the tail, the request
       listener keeps reading, so a late SnapshotRequest is consumed instead of
       sitting unread in the kernel buffer and turning the close into an RST
       (which would destroy the in-flight tail in both directions).
     */
    feed_thread.join(); // all MarketActions produced

    running.store(false); // let the sender drain the tail, then exit
    sender_thread.join();

    connection_socket.shutdown_read(); // unblock the request listener's recv
    request_thread.join();             // late requests were read; close will be a clean FIN

    const auto end = std::chrono::steady_clock::now();
    auto total_time_cost = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << "total time for this roudn takes" << total_time_cost << " [ms]." << std::endl;
    std::cout << "[server] done\n";
    return EXIT_SUCCESS;
}
