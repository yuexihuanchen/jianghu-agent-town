#include "reactor.hpp"
#include "reactor_platform.hpp"

#ifdef ZHONGNAN_USE_GTEST_COMPAT
#include "gtest_compat.hpp"
#else
#include <gtest/gtest.h>
#endif

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using namespace std::chrono_literals;

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;

struct WinsockGuard {
    WinsockGuard() {
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WinsockGuard() { WSACleanup(); }
};

void close_socket(SocketHandle s) {
    if (s != kInvalidSocket) closesocket(s);
}

void shutdown_write(SocketHandle s) { ::shutdown(s, SD_SEND); }

void set_recv_timeout(SocketHandle s, int ms) {
    DWORD timeout = static_cast<DWORD>(ms);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
}
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;

struct WinsockGuard {};

void close_socket(SocketHandle s) {
    if (s != kInvalidSocket) ::close(s);
}

void shutdown_write(SocketHandle s) { ::shutdown(s, SHUT_WR); }

void set_recv_timeout(SocketHandle s, int ms) {
    timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}
#endif

struct ScopedSocket {
    SocketHandle fd = kInvalidSocket;
    explicit ScopedSocket(SocketHandle handle = kInvalidSocket) : fd(handle) {}
    ~ScopedSocket() { close_socket(fd); }
    ScopedSocket(const ScopedSocket&) = delete;
    ScopedSocket& operator=(const ScopedSocket&) = delete;
};

std::uint16_t pick_free_port() {
    ScopedSocket sock(::socket(AF_INET, SOCK_STREAM, 0));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(sock.fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        return 0;
    }
    socklen_t len = sizeof(addr);
    if (::getsockname(sock.fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        return 0;
    }
    return ntohs(addr.sin_port);
}

SocketHandle connect_loopback(std::uint16_t port) {
    SocketHandle fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd == kInvalidSocket) return kInvalidSocket;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        close_socket(fd);
        return kInvalidSocket;
    }
    set_recv_timeout(fd, 3000);
    return fd;
}

std::string make_frame(const zhongnan::Json& msg) {
    const std::string body = msg.dump();
    const auto sz = static_cast<std::uint32_t>(body.size());
    std::string frame;
    frame.reserve(4 + sz);
    frame.push_back(static_cast<char>((sz >> 24) & 0xff));
    frame.push_back(static_cast<char>((sz >> 16) & 0xff));
    frame.push_back(static_cast<char>((sz >> 8) & 0xff));
    frame.push_back(static_cast<char>(sz & 0xff));
    frame.append(body);
    return frame;
}

bool send_all(SocketHandle fd, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const auto n = ::send(fd, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

bool recv_exact(SocketHandle fd, char* out, std::size_t len) {
    std::size_t got = 0;
    while (got < len) {
        const auto n = ::recv(fd, out + got, static_cast<int>(len - got), 0);
        if (n <= 0) return false;
        got += static_cast<std::size_t>(n);
    }
    return true;
}

std::optional<zhongnan::Json> read_frame(SocketHandle fd) {
    unsigned char hdr[4]{};
    if (!recv_exact(fd, reinterpret_cast<char*>(hdr), 4)) return std::nullopt;
    const std::uint32_t sz = (static_cast<std::uint32_t>(hdr[0]) << 24) |
                             (static_cast<std::uint32_t>(hdr[1]) << 16) |
                             (static_cast<std::uint32_t>(hdr[2]) << 8) |
                             static_cast<std::uint32_t>(hdr[3]);
    std::string payload(sz, '\0');
    if (!recv_exact(fd, payload.data(), sz)) return std::nullopt;
    return zhongnan::Json::parse(payload);
}

struct ReactorRunner {
    zhongnan::Reactor& reactor;
    std::thread loop;
    explicit ReactorRunner(zhongnan::Reactor& r) : reactor(r), loop([&] { reactor.run(); }) {}
    ~ReactorRunner() {
        reactor.stop();
        if (loop.joinable()) loop.join();
    }
};

struct Signal {
    std::mutex mu;
    std::condition_variable cv;
    bool set = false;

    void notify() {
        {
            std::lock_guard<std::mutex> lock(mu);
            set = true;
        }
        cv.notify_all();
    }

    bool wait_for(std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mu);
        return cv.wait_for(lock, timeout, [this] { return set; });
    }
};

TEST(ReactorEdgeTest, HalfCloseDeliversLastFrameReply) {
    [[maybe_unused]] WinsockGuard winsock;
    const std::uint16_t port = pick_free_port();
    ASSERT_NE(port, 0u);

    zhongnan::Reactor* reactor_ptr = nullptr;
    zhongnan::Reactor reactor(
        port, 500ms,
        [&](std::shared_ptr<const zhongnan::Request> req) {
            reactor_ptr->finish(*req, zhongnan::Json{
                                          {"ok", true},
                                          {"echo", req->op},
                                          {"payload_len", req->input.value("blob", std::string{}).size()},
                                      });
        },
        "127.0.0.1");
    reactor_ptr = &reactor;

    ReactorRunner runner(reactor);

    // Test 1: small frame + immediate SHUT_WR (repeated to exercise EPOLLIN|EPOLLRDHUP race).
    for (int i = 0; i < 10; ++i) {
        ScopedSocket client(connect_loopback(port));
        ASSERT_NE(client.fd, kInvalidSocket);
        const std::string id = "half-" + std::to_string(i);
        ASSERT_TRUE(send_all(client.fd, make_frame({{"id", id}, {"op", "ping"}})));
        shutdown_write(client.fd);

        const auto reply = read_frame(client.fd);
        ASSERT_TRUE(reply.has_value());
        EXPECT_EQ((*reply)["ok"].get<bool>(), true);
        EXPECT_EQ((*reply)["id"].get<std::string>(), id);
        EXPECT_EQ((*reply)["echo"].get<std::string>(), "ping");

        char trailing = 0;
        EXPECT_EQ(::recv(client.fd, &trailing, 1, 0), 0);
    }

    // Test 2: multi-chunk (>8KB) frame + immediate SHUT_WR.
    {
        ScopedSocket client(connect_loopback(port));
        ASSERT_NE(client.fd, kInvalidSocket);
        std::string blob(20000, 'x');
        ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "big-half"}, {"op", "ping"}, {"blob", blob}})));
        shutdown_write(client.fd);

        const auto reply = read_frame(client.fd);
        ASSERT_TRUE(reply.has_value());
        EXPECT_EQ((*reply)["ok"].get<bool>(), true);
        EXPECT_EQ((*reply)["id"].get<std::string>(), "big-half");
        EXPECT_EQ((*reply)["payload_len"].get<std::size_t>(), 20000u);

        char trailing = 0;
        EXPECT_EQ(::recv(client.fd, &trailing, 1, 0), 0);
    }

    // Test 3: >128KB burst (5 x 50KB frames) + immediate SHUT_WR exceeds the 16 x 8KB per-tick read cap.
    // Hold the reactor briefly inside a warmup request while the client buffers all 250KB + FIN into the
    // already-established socket so the next epoll_wait delivers EPOLLIN|EPOLLRDHUP with >128KB queued.
    {
        const std::uint16_t burst_port = pick_free_port();
        ASSERT_NE(burst_port, 0u);
        Signal warmup_started;
        Signal burst_queued;
        zhongnan::Reactor* burst_reactor_ptr = nullptr;
        zhongnan::Reactor burst_reactor(
            burst_port, 500ms,
            [&](std::shared_ptr<const zhongnan::Request> req) {
                if (req->id == "warmup") {
                    warmup_started.notify();
                    burst_queued.wait_for(200ms);
                }
                burst_reactor_ptr->finish(*req, zhongnan::Json{
                                                    {"ok", true},
                                                    {"echo", req->op},
                                                    {"payload_len", req->input.value("blob", std::string{}).size()},
                                                });
            },
            "127.0.0.1");
        burst_reactor_ptr = &burst_reactor;
        ReactorRunner burst_runner(burst_reactor);

        ScopedSocket client(connect_loopback(burst_port));
        ASSERT_NE(client.fd, kInvalidSocket);
        int buf_bytes = 512 * 1024;
        setsockopt(client.fd, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&buf_bytes), sizeof(buf_bytes));

        ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "warmup"}, {"op", "ping"}})));
        ASSERT_TRUE(warmup_started.wait_for(2000ms));

        std::string burst;
        constexpr int kBurstFrames = 5;
        for (int i = 0; i < kBurstFrames; ++i) {
            std::string blob(50000, static_cast<char>('a' + i));
            burst.append(make_frame({{"id", "burst-" + std::to_string(i)}, {"op", "ping"}, {"blob", blob}}));
        }

        bool sent_ok = false;
        std::thread sender([&] {
            sent_ok = send_all(client.fd, burst);
            if (sent_ok) shutdown_write(client.fd);
            burst_queued.notify();
        });
        sender.join();
        ASSERT_TRUE(sent_ok);

        const auto warmup_reply = read_frame(client.fd);
        ASSERT_TRUE(warmup_reply.has_value());
        EXPECT_EQ((*warmup_reply)["id"].get<std::string>(), "warmup");

        for (int i = 0; i < kBurstFrames; ++i) {
            const auto reply = read_frame(client.fd);
            ASSERT_TRUE(reply.has_value());
            EXPECT_EQ((*reply)["ok"].get<bool>(), true);
            EXPECT_EQ((*reply)["id"].get<std::string>(), "burst-" + std::to_string(i));
            EXPECT_EQ((*reply)["payload_len"].get<std::size_t>(), 50000u);
        }

        char trailing = 0;
        EXPECT_EQ(::recv(client.fd, &trailing, 1, 0), 0);
    }
}

TEST(ReactorEdgeTest, PortableOrPlatformCloseUnknownKeyIsNoop) {
    [[maybe_unused]] WinsockGuard winsock;
    const std::uint16_t port = pick_free_port();
    ASSERT_NE(port, 0u);
    auto platform = zhongnan::make_reactor_platform(port, "127.0.0.1");
    EXPECT_NO_THROW(platform->close(999999));
    EXPECT_NO_THROW(platform->want_write(999999, true));
    EXPECT_NO_THROW(platform->want_write(999999, false));
}

#ifdef __linux__
TEST(ReactorEdgeTest, EpollEmfileDoesNotCrashServer) {
    const pid_t pid = ::fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        const std::uint16_t port = pick_free_port();
        if (port == 0) _exit(10);

        zhongnan::Reactor* reactor_ptr = nullptr;
        zhongnan::Reactor reactor(
            port, 500ms,
            [&](std::shared_ptr<const zhongnan::Request> req) {
                reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", req->op}});
            },
            "127.0.0.1");
        reactor_ptr = &reactor;

        std::thread loop([&] { reactor.run(); });

        const int existing_fd = connect_loopback(port);
        if (existing_fd < 0) _exit(11);
        if (!send_all(existing_fd, make_frame({{"id", "before"}, {"op", "ping"}}))) _exit(12);
        const auto before = read_frame(existing_fd);
        if (!before || !before->value("ok", false)) _exit(13);

        const int extra_fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (extra_fd < 0) _exit(14);
        set_recv_timeout(extra_fd, 2000);

        rlimit limit{};
        if (::getrlimit(RLIMIT_NOFILE, &limit) != 0) _exit(15);
        rlim_t target = static_cast<rlim_t>(extra_fd) + 16;
        if (target < 64) target = 64;
        if (target > limit.rlim_cur) target = limit.rlim_cur;
        limit.rlim_cur = target;
        if (::setrlimit(RLIMIT_NOFILE, &limit) != 0) _exit(16);

        std::vector<int> fillers;
        while (true) {
            const int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
            if (fd < 0) {
                if (errno != EMFILE && errno != ENFILE) _exit(17);
                break;
            }
            fillers.push_back(fd);
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(port);
        if (::connect(extra_fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) _exit(18);

        // Server should drain and close extra_fd via idle_fd_ without crashing.
        char probe = 0;
        const auto dropped_res = ::recv(extra_fd, &probe, 1, 0);
        if (!(dropped_res == 0 || (dropped_res < 0 && errno == ECONNRESET))) _exit(19);

        // Existing client must still receive valid replies!
        if (!send_all(existing_fd, make_frame({{"id", "after"}, {"op", "ping"}}))) _exit(20);
        const auto after = read_frame(existing_fd);
        if (!after || !after->value("ok", false) || after->value("id", "") != "after") _exit(21);

        for (int fd : fillers) ::close(fd);
        ::close(extra_fd);
        ::close(existing_fd);
        reactor.stop();
        loop.join();
        _exit(0);
    }

    int status = 0;
    ASSERT_EQ(::waitpid(pid, &status, 0), pid);
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}
#endif

}  // namespace
