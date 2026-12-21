#include "udp_socket.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>

namespace networkFrame {

UdpSocket::UdpSocket() : fd_(::socket(AF_INET, SOCK_DGRAM, 0)) {
    if (fd_ < 0) {
        throw std::runtime_error("UDP socket creation failed");
    }
}

UdpSocket::UdpSocket(Role role, const std::string &destination_group_address, std::uint16_t port)
    : UdpSocket() {
    const in_addr_t group_address = ::inet_addr(destination_group_address.c_str());
    if (role == Role::Publisher) {
        destination_.sin_family = AF_INET;
        destination_.sin_port = htons(port);
        destination_.sin_addr.s_addr = group_address;

        const unsigned char loopback = 1;
        if (::setsockopt(fd_, IPPROTO_IP, IP_MULTICAST_LOOP, &loopback, sizeof(loopback)) < 0) {
            throw std::runtime_error("IP_MULTICAST_LOOP failed");
        }
        return;
    }

    const int reuse = 1;
    if (::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        throw std::runtime_error("SO_REUSEADDR failed");
    }
#ifdef __APPLE__
    if (::setsockopt(fd_, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse)) < 0) {
        throw std::runtime_error("SO_REUSEPORT failed");
    }
#endif

    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(fd_, reinterpret_cast<const sockaddr *>(&local), sizeof(local)) < 0) {
        throw std::runtime_error("UDP bind failed");
    }

    ip_mreq membership{};
    membership.imr_multiaddr.s_addr = group_address;
    membership.imr_interface.s_addr = htonl(INADDR_ANY);
    if (::setsockopt(fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof(membership)) < 0) {
        throw std::runtime_error("IP_ADD_MEMBERSHIP failed");
    }
}

UdpSocket::~UdpSocket() { close_fd(); }

void UdpSocket::close_fd() noexcept {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

UdpSocket UdpSocket::publisher(const std::string &destination_group_address, std::uint16_t port) {
    return UdpSocket(Role::Publisher, destination_group_address, port);
}

UdpSocket UdpSocket::subscriber(const std::string &destination_group_address, std::uint16_t port) {
    return UdpSocket(Role::Subscriber, destination_group_address, port);
}

void UdpSocket::send_datagram(const void *buffer, std::size_t length) const {
    ssize_t sent;
    while (true) {
        sent = ::sendto(fd_, buffer, length, 0, reinterpret_cast<const sockaddr *>(&destination_),
                        sizeof(destination_));
        if (sent >= 0 || errno != EINTR) {
            break;
        }
    }

    if (sent < 0) {
        throw std::runtime_error("sendto failed");
    }
    if (static_cast<std::size_t>(sent) != length) {
        throw std::runtime_error("Incomplete UDP datagram send");
    }
}

std::size_t UdpSocket::recv_datagram(void *buffer, std::size_t capacity) const {
    iovec bytes{buffer, capacity};
    msghdr message_holder{};
    message_holder.msg_iov = &bytes;
    message_holder.msg_iovlen = 1;

    ssize_t received;
    while (true) {
        received = ::recvmsg(fd_, &message_holder, 0);
        if (received >= 0 || errno != EINTR) {
            break;
        }
    }

    if (received < 0) {
        throw std::runtime_error("recvmsg failed");
    }
    if ((message_holder.msg_flags & MSG_TRUNC) != 0) {
        throw std::runtime_error("UDP datagram exceeded receive buffer");
    }
    return static_cast<std::size_t>(received);
}

} // namespace networkFrame
