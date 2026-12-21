#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <poll.h>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "framing.h"
#include "market_data.pb.h"
#include "parse_event.h"
#include "tcp_socket.h"
#include "udp_socket.h"

namespace {
namespace wire = MarketDataDisseminationProtoBuff;
using Clock = std::chrono::steady_clock;

constexpr std::uint16_t kTcpPort = 9001;
constexpr std::uint16_t kUdpPort = 9002;
constexpr char kMulticastGroup[] = "239.255.0.1";
constexpr auto kUdpPollInterval = std::chrono::milliseconds(10);
constexpr auto kUdpDrainWindow = std::chrono::milliseconds(50);

struct PrivateFills {
    std::mutex mutex;
    std::set<std::pair<std::string, std::string>> ids;
};

void update_strategy(const wire::Fill &) {}

void receive_private_feed(const networkFrame::TcpSocket &connection, PrivateFills &private_fills,
                          std::mutex &output_mutex) {
    wire::MarketInfo info;
    while (networkFrame::recv_message(connection, info)) {
        if (info.has_snapshot()) {
            const std::lock_guard output_lock(output_mutex);
            ParseEvent::print_snapshot(info.snapshot());
        } else if (info.has_fill()) {
            const auto &fill = info.fill();
            bool first_private_fill;
            {
                const std::lock_guard fill_lock(private_fills.mutex);
                first_private_fill = private_fills.ids.emplace(fill.match_id(), fill.order_id()).second;
            }
            if (first_private_fill) {
                update_strategy(fill);
                const std::lock_guard output_lock(output_mutex);
                ParseEvent::print_fill(fill, "TCP");
            }
        }
    }
}

void receive_public_feed(const networkFrame::UdpSocket &subscriber, const std::atomic<bool> &tcp_closed,
                         PrivateFills &private_fills, std::mutex &output_mutex) {
    std::array<char, 65536> buffer;
    wire::MarketInfo info;
    std::uint64_t last_public_seq = 0;
    pollfd socket_ready{subscriber.fd(), POLLIN, 0};
    auto drain_deadline = Clock::time_point::max();

    while (Clock::now() < drain_deadline) {
        if (tcp_closed.load() && drain_deadline == Clock::time_point::max()) {
            drain_deadline = Clock::now() + kUdpDrainWindow;
        }
        const int ready = ::poll(&socket_ready, 1, static_cast<int>(kUdpPollInterval.count()));
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready < 0 || (socket_ready.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            throw std::runtime_error("UDP poll failed");
        }
        if ((socket_ready.revents & POLLIN) == 0) {
            continue;
        }

        const auto size = subscriber.recv_datagram(buffer.data(), buffer.size());
        if (!info.ParseFromArray(buffer.data(), static_cast<int>(size)) ||
            (!info.has_action() && !info.has_fill())) {
            continue;
        }

        bool already_received_privately = false;
        if (info.has_fill()) {
            const auto &fill = info.fill();
            const std::lock_guard fill_lock(private_fills.mutex);
            already_received_privately = private_fills.ids.contains({fill.match_id(), fill.order_id()});
        }

        const auto seq = info.has_fill() ? info.fill().seq() : info.action().seq();
        const std::lock_guard output_lock(output_mutex);
        if (seq > last_public_seq) {
            if (last_public_seq != 0 && seq - last_public_seq > 1) {
                std::cerr << "[client] UDP sequence gap after " << last_public_seq << ", received "
                          << seq << '\n';
            }
            last_public_seq = seq;
        }
        if (info.has_action()) {
            ParseEvent::print_action(info.action());
        } else if (!already_received_privately) {
            ParseEvent::print_fill(info.fill(), "UDP");
        }
    }
}
} // namespace

int main(int argc, char **argv) {
    const std::string host = (argc > 1) ? argv[1] : "127.0.0.1";
    try {
        const auto subscriber = networkFrame::UdpSocket::subscriber(kMulticastGroup, kUdpPort);
        const auto connection = networkFrame::TcpSocket::connect_to(host, kTcpPort);
        std::cout << "[client] connected to " << host << ':' << kTcpPort << '\n';

        PrivateFills private_fills;
        std::mutex output_mutex;
        std::atomic<bool> tcp_closed{false};
        bool udp_failed = false;
        std::thread udp_thread([&] {
            try {
                receive_public_feed(subscriber, tcp_closed, private_fills, output_mutex);
            } catch (const std::exception &error) {
                udp_failed = true;
                connection.shutdown_read();
                const std::lock_guard output_lock(output_mutex);
                std::cerr << "[client] " << error.what() << '\n';
            }
        });

        bool tcp_failed = false;
        try {
            receive_private_feed(connection, private_fills, output_mutex);
        } catch (const std::exception &error) {
            tcp_failed = true;
            const std::lock_guard output_lock(output_mutex);
            std::cerr << "[client] " << error.what() << '\n';
        }
        tcp_closed.store(true);
        udp_thread.join();

        std::cout << "[client] stream closed\n";
        return (tcp_failed || udp_failed) ? EXIT_FAILURE : EXIT_SUCCESS;
    } catch (const std::exception &error) {
        std::cerr << "[client] " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
