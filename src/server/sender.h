#pragma once

#include <atomic>
#include <queue>

#include "market_data.pb.h"
#include "spin_lock.h"
#include "tcp_socket.h"
#include "udp_socket.h"

/*
Drains the shared queue in order. Sends snapshots over TCP and order actions
over UDP. Sends fills over TCP, waits 1 ms, then multicasts them over UDP.
 */
namespace Sender {

namespace wire = MarketDataDisseminationProtoBuff; // generated protobuf types

void run(const networkFrame::TcpSocket &connection_socket, const networkFrame::UdpSocket &udp_publisher,
         std::queue<wire::MarketInfo> &info_queue,
         SpinLock &lock, const std::atomic<bool> &running, std::atomic_int32_t &info_queue_size);

} // namespace Sender
