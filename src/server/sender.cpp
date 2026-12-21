#include "sender.h"

#include "framing.h"
#include <chrono>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

namespace Sender {

void run(const networkFrame::TcpSocket &connection_socket, const networkFrame::UdpSocket &udp_publisher,
         std::queue<wire::MarketInfo> &info_queue,
         SpinLock &lock, const std::atomic<bool> &running, std::atomic_int32_t &info_queue_size) {
    constexpr auto kFillDelay = std::chrono::milliseconds(1);
    std::string payload;
    while (true) {
        const bool accepting_messages = running.load();
        if (info_queue_size.load() == 0) {
            if (!accepting_messages) {
                break;
            }
            continue;
        }

        wire::MarketInfo info;
        {
            const std::lock_guard queue_lock(lock);
            info = std::move(info_queue.front());
            info_queue.pop();
            info_queue_size--;
        }

        const auto body = info.body_case();
        if (body == wire::MarketInfo::BODY_NOT_SET) {
            continue;
        }
        if (body == wire::MarketInfo::kSnapshot || body == wire::MarketInfo::kFill) {
            if (!networkFrame::send_message(connection_socket, info)) {
                std::cerr << "[sender] client disconnected\n";
                break;
            }
            if (body == wire::MarketInfo::kSnapshot) {
                continue;
            }
            const auto deadline = std::chrono::steady_clock::now() + kFillDelay;
            while (std::chrono::steady_clock::now() < deadline) {
            }
        }

        if (!info.SerializeToString(&payload)) {
            std::cerr << "[sender] failed to serialize UDP message\n";
            break;
        }
        try {
            udp_publisher.send_datagram(payload.data(), payload.size());
        } catch (const std::runtime_error &error) {
            std::cerr << "[sender] " << error.what() << '\n';
            break;
        }
    }
    std::cout << "[sender] exiting\n";
}

} // namespace Sender
