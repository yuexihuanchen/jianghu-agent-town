#include "reactor.hpp"
#include "reactor_platform.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace zhongnan {
namespace {

[[noreturn]] void system_failure(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

bool transient() {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

class Fd {
public:
    explicit Fd(int fd) : fd_(fd) {
        if (fd < 0) system_failure("open descriptor");
    }
    ~Fd() { if (fd_ >= 0) ::close(fd_); }
    Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int get() const { return fd_; }

private:
    int fd_;
};

sigset_t shutdown_signals() {
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    return mask;
}

Fd make_signal_fd() {
    auto mask = shutdown_signals();
    return Fd(signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC));
}

Fd make_listener(std::uint16_t port, const std::string& host) {
    Fd listener(socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    int enabled = 1;
    if (setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) < 0) {
        system_failure("set SO_REUSEADDR");
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    if (inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1) {
        throw std::invalid_argument("invalid listen IPv4 address");
    }
    address.sin_port = htons(port);
    if (bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) < 0 ||
        listen(listener.get(), 128) < 0) {
        system_failure("start game listener");
    }
    return listener;
}

class EpollPlatform final : public ReactorPlatform {
public:
    EpollPlatform(std::uint16_t port, const std::string& host) : listener_(make_listener(port, host)) {
        watch(listener_->get(), listener_key, EPOLLIN, EPOLL_CTL_ADD);
        watch(wakeup_.get(), wakeup_key, EPOLLIN, EPOLL_CTL_ADD);
        watch(signals_.get(), shutdown_key, EPOLLIN, EPOLL_CTL_ADD);
        idle_fd_ = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    }

    ~EpollPlatform() override {
        if (idle_fd_ >= 0) {
            ::close(idle_fd_);
            idle_fd_ = -1;
        }
    }

    int wait(ReadyEvent* ready, std::chrono::milliseconds timeout) override {
        std::array<epoll_event, event_batch_size> native{};
        const int size = epoll_wait(poller_.get(), native.data(), native.size(), static_cast<int>(timeout.count()));
        if (size < 0) {
            if (errno == EINTR) return 0;
            system_failure("epoll_wait");
        }
        for (int i = 0; i < size; ++i) {
            const auto& event = native[static_cast<std::size_t>(i)];
            const auto key = event.data.u64;
            if (key == wakeup_key) {
                std::uint64_t count;
                while (read(wakeup_.get(), &count, sizeof(count)) < 0 && errno == EINTR) {}
            } else if (key == shutdown_key) {
                signalfd_siginfo info{};
                while (read(signals_.get(), &info, sizeof(info)) < 0 && errno == EINTR) {}
            }
            ready[i] = {
                key,
                (event.events & EPOLLIN) != 0,
                (event.events & EPOLLOUT) != 0,
                (event.events & EPOLLRDHUP) != 0,
                (event.events & (EPOLLERR | EPOLLHUP)) != 0,
            };
        }
        return size;
    }

    bool accept(std::uint64_t key, bool keep, std::string* peer_ip = nullptr) override {
        if (!listener_) return false;
        sockaddr_in peer{};
        socklen_t peer_len = sizeof(peer);
        const int fd = accept4(listener_->get(), reinterpret_cast<sockaddr*>(&peer), &peer_len,
                               SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) {
            if (transient() || errno == ECONNABORTED) return false;
            if (errno == EMFILE || errno == ENFILE) {
                if (idle_fd_ >= 0) {
                    ::close(idle_fd_);
                    idle_fd_ = -1;
                    const int dropped = accept4(listener_->get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                    if (dropped >= 0) ::close(dropped);
                    idle_fd_ = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
                }
                return false;
            }
            system_failure("accept");
        }
        if (peer_ip != nullptr) {
            char buf[INET_ADDRSTRLEN]{};
            if (inet_ntop(AF_INET, &peer.sin_addr, buf, sizeof(buf)) != nullptr) {
                *peer_ip = buf;
            } else {
                peer_ip->clear();
            }
        }
        Fd client(fd);
        if (keep) {
            watch(fd, key, EPOLLIN | EPOLLRDHUP, EPOLL_CTL_ADD);
            clients_.try_emplace(key, std::move(client));
        }
        return true;
    }

    void close(std::uint64_t key) override {
        clients_.erase(key);
        if (idle_fd_ < 0) {
            idle_fd_ = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        }
    }

    void stop_listening() override { listener_.reset(); }

    void want_write(std::uint64_t key, bool enabled) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return;
        found->second.write_enabled = enabled;
        update_watch(key, found->second);
    }

    void stop_reading(std::uint64_t key) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return;
        if (!found->second.read_enabled) return;
        found->second.read_enabled = false;
        update_watch(key, found->second);
    }

    std::ptrdiff_t receive(std::uint64_t key, char* data, std::size_t size) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return -2;
        const auto n = recv(found->second.fd.get(), data, size, 0);
        if (n > 0) return n;
        if (n == 0) return -1;
        return transient() ? 0 : -2;
    }

    std::ptrdiff_t send(std::uint64_t key, const char* data, std::size_t size) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return -1;
        const auto n = ::send(found->second.fd.get(), data, size, MSG_NOSIGNAL);
        return n < 0 && transient() ? 0 : n;
    }

    void wake() override {
        const std::uint64_t increment = 1;
        while (write(wakeup_.get(), &increment, sizeof(increment)) < 0 && errno == EINTR) {}
    }

private:
    struct Client {
        explicit Client(Fd fd) : fd(std::move(fd)) {}
        Fd fd;
        bool read_enabled = true;
        bool write_enabled = false;
    };

    void update_watch(std::uint64_t key, const Client& client) {
        std::uint32_t flags = 0;
        if (client.read_enabled) flags |= EPOLLIN | EPOLLRDHUP;
        if (client.write_enabled) flags |= EPOLLOUT;
        watch(client.fd.get(), key, flags, EPOLL_CTL_MOD);
    }

    void watch(int fd, std::uint64_t key, std::uint32_t events, int operation) {
        epoll_event event{};
        event.events = events;
        event.data.u64 = key;
        if (epoll_ctl(poller_.get(), operation, fd, &event) < 0) system_failure("epoll_ctl");
    }

    Fd poller_{epoll_create1(EPOLL_CLOEXEC)};
    Fd wakeup_{eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)};
    Fd signals_{make_signal_fd()};
    std::optional<Fd> listener_;
    std::unordered_map<std::uint64_t, Client> clients_;
    int idle_fd_{-1};
};

}  // namespace

void block_shutdown_signals() {
    auto mask = shutdown_signals();
    const int status = pthread_sigmask(SIG_BLOCK, &mask, nullptr);
    if (status != 0) throw std::system_error(status, std::generic_category(), "block signals");
}

std::unique_ptr<ReactorPlatform> make_reactor_platform(std::uint16_t port, const std::string& address) {
    return std::make_unique<EpollPlatform>(port, address);
}

}  // namespace zhongnan
