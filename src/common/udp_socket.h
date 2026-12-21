#pragma once

#include <cstddef>
#include <cstdint>
#include <netinet/in.h>
#include <string>

namespace networkFrame {

class UdpSocket {
  public:
    ~UdpSocket();

    UdpSocket(const UdpSocket &) = delete;
    UdpSocket &operator=(const UdpSocket &) = delete;
    UdpSocket(UdpSocket &&other) = delete;
    UdpSocket &operator=(UdpSocket &&other) = delete;
    static UdpSocket publisher(const std::string &destination_group_address, std::uint16_t port);

    static UdpSocket subscriber(const std::string &destination_group_address, std::uint16_t port);

    void send_datagram(const void *buffer, std::size_t length) const;
    std::size_t recv_datagram(void *buffer, std::size_t capacity) const;
    int fd() const { return fd_; }

  private:
    enum class Role { Publisher, Subscriber };

    UdpSocket();
    UdpSocket(Role role, const std::string &destination_group_address, std::uint16_t port);
    void close_fd() noexcept;

    int fd_;
    sockaddr_in destination_{};
};

} // namespace networkFrame
