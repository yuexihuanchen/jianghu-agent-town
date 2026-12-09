#include "metrics.hpp"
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
        return cv.wait_until(lock, std::chrono::system_clock::now() + timeout, [this] { return set; });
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

TEST(ReactorEdgeTest, PushEventDeliveredToPeerWithoutCorruptingPendingRequest) {
    [[maybe_unused]] WinsockGuard winsock;
    const std::uint16_t port = pick_free_port();
    ASSERT_NE(port, 0u);

    zhongnan::ServerMetrics metrics;
    zhongnan::Reactor* reactor_ptr = nullptr;
    bool subscribed_before = true;
    bool subscribed_after_enable = false;
    bool subscribed_after_disable = true;
    std::string observed_peer_ip;

    zhongnan::Reactor reactor(
        port, 500ms,
        [&](std::shared_ptr<const zhongnan::Request> req) {
            observed_peer_ip = req->peer_ip;
            if (req->op == "sub_and_push") {
                subscribed_before = reactor_ptr->is_subscribed(req->connection);
                reactor_ptr->set_subscribed(req->connection, true);
                subscribed_after_enable = reactor_ptr->is_subscribed(req->connection);
                reactor_ptr->push_event(req->connection, zhongnan::Json{
                                                             {"event", "peer_moved"},
                                                             {"scene", "courtyard"},
                                                             {"actor_id", 42},
                                                             {"name", "杨过"},
                                                             {"tile", 3},
                                                         });
                reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", "sub_and_push"}});
            } else if (req->op == "unsub") {
                reactor_ptr->set_subscribed(req->connection, false);
                subscribed_after_disable = reactor_ptr->is_subscribed(req->connection);
                reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", "unsub"}});
            }
        },
        "127.0.0.1", 0, &metrics);
    reactor_ptr = &reactor;
    ReactorRunner runner(reactor);

    ScopedSocket client(connect_loopback(port));
    ASSERT_NE(client.fd, kInvalidSocket);

    ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "req-push-1"}, {"op", "sub_and_push"}})));

    const auto frame1 = read_frame(client.fd);
    ASSERT_TRUE(frame1.has_value());
    EXPECT_FALSE(frame1->contains("id"));
    EXPECT_EQ(frame1->at("event").get<std::string>(), "peer_moved");
    EXPECT_EQ(frame1->at("scene").get<std::string>(), "courtyard");
    EXPECT_EQ(frame1->at("tile").get<int>(), 3);

    const auto frame2 = read_frame(client.fd);
    ASSERT_TRUE(frame2.has_value());
    EXPECT_EQ(frame2->at("id").get<std::string>(), "req-push-1");
    EXPECT_TRUE(frame2->at("ok").get<bool>());
    EXPECT_EQ(frame2->at("echo").get<std::string>(), "sub_and_push");

    ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "req-unsub"}, {"op", "unsub"}})));
    const auto frame3 = read_frame(client.fd);
    ASSERT_TRUE(frame3.has_value());
    EXPECT_EQ(frame3->at("id").get<std::string>(), "req-unsub");
    EXPECT_TRUE(frame3->at("ok").get<bool>());

    EXPECT_FALSE(subscribed_before);
    EXPECT_TRUE(subscribed_after_enable);
    EXPECT_FALSE(subscribed_after_disable);
    EXPECT_EQ(observed_peer_ip, "127.0.0.1");
}

TEST(ReactorEdgeTest, PushEventDropsBestEffortOnBackpressureAndRejectsDisconnectedOrPeerEof) {
    [[maybe_unused]] WinsockGuard winsock;
    const std::uint16_t port = pick_free_port();
    ASSERT_NE(port, 0u);

    zhongnan::ServerMetrics metrics;
    zhongnan::Reactor* reactor_ptr = nullptr;
    bool push_unknown_ok = true;
    bool push_fit_1 = false;
    bool push_fit_2 = false;
    bool push_fit_3 = false;
    bool push_overflow_dropped = true;
    bool push_oversized_dropped = true;

    Signal eof_check_done;
    bool eof_is_subscribed = true;
    bool eof_push_ok = true;

    zhongnan::Reactor reactor(
        port, 500ms,
        [&](std::shared_ptr<const zhongnan::Request> req) {
            if (req->op == "backpressure") {
                push_unknown_ok = reactor_ptr->push_event(999999, zhongnan::Json{{"event", "ghost"}});
                const std::string chunk(40000, 'p');
                push_fit_1 = reactor_ptr->push_event(req->connection, zhongnan::Json{{"event", "burst"}, {"seq", 1}, {"pad", chunk}});
                push_fit_2 = reactor_ptr->push_event(req->connection, zhongnan::Json{{"event", "burst"}, {"seq", 2}, {"pad", chunk}});
                push_fit_3 = reactor_ptr->push_event(req->connection, zhongnan::Json{{"event", "burst"}, {"seq", 3}, {"pad", chunk}});
                // 4th 40KB push exceeds max_output (128KB): must return false without disconnecting peer.
                push_overflow_dropped = reactor_ptr->push_event(req->connection, zhongnan::Json{{"event", "burst"}, {"seq", 4}, {"pad", chunk}});
                // Oversized frame (>64KB max_frame): must return false without disconnecting peer.
                push_oversized_dropped = reactor_ptr->push_event(req->connection, zhongnan::Json{{"event", "huge"}, {"pad", std::string(70000, 'h')}});
                reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", "backpressure"}});
            } else if (req->op == "eof_test") {
                const auto conn = req->connection;
                reactor_ptr->set_subscribed(conn, true);
                reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", "eof_test"}});
                reactor_ptr->post([&, conn] {
                    eof_is_subscribed = reactor_ptr->is_subscribed(conn);
                    eof_push_ok = reactor_ptr->push_event(conn, zhongnan::Json{{"event", "after_eof"}});
                    eof_check_done.notify();
                });
            } else {
                reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", req->op}});
            }
        },
        "127.0.0.1", 0, &metrics);
    reactor_ptr = &reactor;
    ReactorRunner runner(reactor);

    // 1. Backpressure drop must NOT disconnect healthy peer.
    {
        ScopedSocket client(connect_loopback(port));
        ASSERT_NE(client.fd, kInvalidSocket);
        ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "bp-1"}, {"op", "backpressure"}})));

        for (int seq = 1; seq <= 3; ++seq) {
            const auto ev = read_frame(client.fd);
            ASSERT_TRUE(ev.has_value());
            EXPECT_FALSE(ev->contains("id"));
            EXPECT_EQ(ev->at("event").get<std::string>(), "burst");
            EXPECT_EQ(ev->at("seq").get<int>(), seq);
        }

        const auto reply = read_frame(client.fd);
        ASSERT_TRUE(reply.has_value());
        EXPECT_EQ(reply->at("id").get<std::string>(), "bp-1");
        EXPECT_TRUE(reply->at("ok").get<bool>());

        // Connection must still be healthy and serve subsequent requests.
        ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "bp-alive"}, {"op", "ping"}})));
        const auto alive = read_frame(client.fd);
        ASSERT_TRUE(alive.has_value());
        EXPECT_EQ(alive->at("id").get<std::string>(), "bp-alive");
        EXPECT_TRUE(alive->at("ok").get<bool>());
    }

    EXPECT_FALSE(push_unknown_ok);
    EXPECT_TRUE(push_fit_1);
    EXPECT_TRUE(push_fit_2);
    EXPECT_TRUE(push_fit_3);
    EXPECT_FALSE(push_overflow_dropped);
    EXPECT_FALSE(push_oversized_dropped);

    // 2. Half-closed (peer_eof) connection must not be treated as subscribed or receive push events.
    {
        ScopedSocket client(connect_loopback(port));
        ASSERT_NE(client.fd, kInvalidSocket);
        ASSERT_TRUE(send_all(client.fd, make_frame({{"id", "eof-1"}, {"op", "eof_test"}})));
        shutdown_write(client.fd);

        const auto reply = read_frame(client.fd);
        ASSERT_TRUE(reply.has_value());
        EXPECT_EQ(reply->at("id").get<std::string>(), "eof-1");
        EXPECT_TRUE(reply->at("ok").get<bool>());

        char trailing = 0;
        EXPECT_EQ(::recv(client.fd, &trailing, 1, 0), 0);
        ASSERT_TRUE(eof_check_done.wait_for(2000ms));
        EXPECT_FALSE(eof_is_subscribed);
        EXPECT_FALSE(eof_push_ok);
    }
}

TEST(ReactorEdgeTest, PerIpConnectionCapRejectsExcessConnections) {
    [[maybe_unused]] WinsockGuard winsock;
    const std::uint16_t port = pick_free_port();
    ASSERT_NE(port, 0u);

    zhongnan::ServerMetrics metrics;
    zhongnan::Reactor* reactor_ptr = nullptr;
    zhongnan::Reactor reactor(
        port, 500ms,
        [&](std::shared_ptr<const zhongnan::Request> req) {
            reactor_ptr->finish(*req, zhongnan::Json{{"ok", true}, {"echo", req->op}});
        },
        "127.0.0.1", 2, &metrics);
    reactor_ptr = &reactor;
    ReactorRunner runner(reactor);

    ScopedSocket client1(connect_loopback(port));
    ASSERT_NE(client1.fd, kInvalidSocket);
    ASSERT_TRUE(send_all(client1.fd, make_frame({{"id", "c1-a"}, {"op", "ping"}})));
    const auto r1a = read_frame(client1.fd);
    ASSERT_TRUE(r1a.has_value());
    EXPECT_TRUE(r1a->at("ok").get<bool>());

    ScopedSocket client2(connect_loopback(port));
    ASSERT_NE(client2.fd, kInvalidSocket);
    ASSERT_TRUE(send_all(client2.fd, make_frame({{"id", "c2-a"}, {"op", "ping"}})));
    const auto r2a = read_frame(client2.fd);
    ASSERT_TRUE(r2a.has_value());
    EXPECT_TRUE(r2a->at("ok").get<bool>());

    // 3rd connection from 127.0.0.1 must be immediately closed by the server cap (max_per_ip = 2).
    {
        ScopedSocket client3(connect_loopback(port));
        ASSERT_NE(client3.fd, kInvalidSocket);
        char probe = 0;
        const auto n = ::recv(client3.fd, &probe, 1, 0);
        EXPECT_LE(n, 0);
    }

    EXPECT_GE(metrics.rejected_per_ip.load(std::memory_order_relaxed), 1u);

    // First 2 connections must remain completely healthy.
    ASSERT_TRUE(send_all(client1.fd, make_frame({{"id", "c1-b"}, {"op", "ping"}})));
    const auto r1b = read_frame(client1.fd);
    ASSERT_TRUE(r1b.has_value());
    EXPECT_EQ(r1b->at("id").get<std::string>(), "c1-b");
    EXPECT_TRUE(r1b->at("ok").get<bool>());

    ASSERT_TRUE(send_all(client2.fd, make_frame({{"id", "c2-b"}, {"op", "ping"}})));
    const auto r2b = read_frame(client2.fd);
    ASSERT_TRUE(r2b.has_value());
    EXPECT_EQ(r2b->at("id").get<std::string>(), "c2-b");
    EXPECT_TRUE(r2b->at("ok").get<bool>());

    // Closing client1 frees its per-IP slot so client4 can connect cleanly.
    close_socket(client1.fd);
    client1.fd = kInvalidSocket;
    for (int attempt = 0; attempt < 40; ++attempt) {
        if (metrics.active_connections.load(std::memory_order_relaxed) <= 1u) break;
        std::this_thread::sleep_for(25ms);
    }
    EXPECT_EQ(metrics.active_connections.load(std::memory_order_relaxed), 1u);

    ScopedSocket client4(connect_loopback(port));
    ASSERT_NE(client4.fd, kInvalidSocket);
    ASSERT_TRUE(send_all(client4.fd, make_frame({{"id", "c4-a"}, {"op", "ping"}})));
    const auto r4a = read_frame(client4.fd);
    ASSERT_TRUE(r4a.has_value());
    EXPECT_EQ(r4a->at("id").get<std::string>(), "c4-a");
    EXPECT_TRUE(r4a->at("ok").get<bool>());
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
