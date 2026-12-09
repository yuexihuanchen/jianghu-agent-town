#include "logger.hpp"
#include "metrics.hpp"
#include "multiplayer_world.hpp"
#include "quest.hpp"

#ifdef ZHONGNAN_USE_GTEST_COMPAT
#include "gtest_compat.hpp"
#else
#include <gtest/gtest.h>
#endif

#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace zhongnan;

TEST(ObservabilityTest, MetricsSnapshotTracksCountersAndLoggerFormatsExceptionWhat) {
    ServerMetrics metrics;
    const auto initial = metrics.snapshot();
    EXPECT_EQ(initial.at("active_connections").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("total_connections").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("rejected_per_ip").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("requests_total").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("requests_ok").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("requests_error").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("busy_rejections").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("db_read_total").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("db_write_total").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("rpc_total").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("rpc_cancelled").get<std::uint64_t>(), 0u);
    EXPECT_EQ(initial.at("push_events_sent").get<std::uint64_t>(), 0u);

    metrics.active_connections.fetch_add(3, std::memory_order_relaxed);
    metrics.total_connections.fetch_add(10, std::memory_order_relaxed);
    metrics.rejected_per_ip.fetch_add(2, std::memory_order_relaxed);
    metrics.requests_total.fetch_add(25, std::memory_order_relaxed);
    metrics.requests_ok.fetch_add(21, std::memory_order_relaxed);
    metrics.requests_error.fetch_add(4, std::memory_order_relaxed);
    metrics.busy_rejections.fetch_add(1, std::memory_order_relaxed);
    metrics.db_read_total.fetch_add(12, std::memory_order_relaxed);
    metrics.db_write_total.fetch_add(9, std::memory_order_relaxed);
    metrics.rpc_total.fetch_add(5, std::memory_order_relaxed);
    metrics.rpc_cancelled.fetch_add(1, std::memory_order_relaxed);
    metrics.push_events_sent.fetch_add(7, std::memory_order_relaxed);

    const auto snap = metrics.snapshot();
    EXPECT_EQ(snap.at("active_connections").get<std::uint64_t>(), 3u);
    EXPECT_EQ(snap.at("total_connections").get<std::uint64_t>(), 10u);
    EXPECT_EQ(snap.at("rejected_per_ip").get<std::uint64_t>(), 2u);
    EXPECT_EQ(snap.at("requests_total").get<std::uint64_t>(), 25u);
    EXPECT_EQ(snap.at("requests_ok").get<std::uint64_t>(), 21u);
    EXPECT_EQ(snap.at("requests_error").get<std::uint64_t>(), 4u);
    EXPECT_EQ(snap.at("busy_rejections").get<std::uint64_t>(), 1u);
    EXPECT_EQ(snap.at("db_read_total").get<std::uint64_t>(), 12u);
    EXPECT_EQ(snap.at("db_write_total").get<std::uint64_t>(), 9u);
    EXPECT_EQ(snap.at("rpc_total").get<std::uint64_t>(), 5u);
    EXPECT_EQ(snap.at("rpc_cancelled").get<std::uint64_t>(), 1u);
    EXPECT_EQ(snap.at("push_events_sent").get<std::uint64_t>(), 7u);

    const std::string formatted =
        Logger::format_line(1700000000123LL, "ERROR", "worker\ninjected", "req-42\r\nFAKE", "sqlite locked\nretry later");
    EXPECT_EQ(formatted, "[1700000000123][ERROR][worker injected][req=req-42  FAKE] sqlite locked retry later\n");
    EXPECT_EQ(formatted.find('\n'), formatted.size() - 1);
    EXPECT_EQ(formatted.find('\r'), std::string::npos);

    std::ostringstream oss;
    try {
        throw std::runtime_error("database disk image is malformed");
    } catch (const std::exception& e) {
        Logger::error("worker", "req-99", e.what(), &oss);
    }
    const std::string logged = oss.str();
    EXPECT_NE(logged.find("][ERROR][worker][req=req-99] database disk image is malformed\n"), std::string::npos);

    // Concurrent logging must never interleave lines.
    std::ostringstream concurrent_out;
    std::vector<std::thread> threads;
    constexpr int kThreads = 4;
    constexpr int kPerThread = 20;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t, &concurrent_out] {
            for (int i = 0; i < kPerThread; ++i) {
                Logger::info("test", "t" + std::to_string(t) + "-" + std::to_string(i), "hello", &concurrent_out);
            }
        });
    }
    for (auto& th : threads) th.join();

    std::istringstream lines(concurrent_out.str());
    std::string line;
    int count = 0;
    while (std::getline(lines, line)) {
        EXPECT_NE(line.find("][INFO][test][req=t"), std::string::npos);
        EXPECT_NE(line.find("] hello"), std::string::npos);
        ++count;
    }
    EXPECT_EQ(count, kThreads * kPerThread);
}

TEST(ObservabilityTest, MultiplayerWorldEmitsAoiPushForSameScenePeers) {
    Quest world(":memory:", 42);
    const auto first = world.guest();
    const auto second = world.guest();
    const auto third = world.guest();
    ASSERT_TRUE(first.value("ok", false));
    ASSERT_TRUE(second.value("ok", false));
    ASSERT_TRUE(third.value("ok", false));

    const auto a = world.resume(first.at("token").get<std::string>());
    const auto b = world.resume(second.at("token").get<std::string>());
    const auto c = world.resume(third.at("token").get<std::string>());
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    ASSERT_TRUE(c.has_value());

    // All three enter courtyard via look (A: conn 101, B: conn 102, C: conn 103).
    ASSERT_TRUE(world.life(*a, 101, "a-init", {{"verb", "look"}, {"life", 1}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*b, 102, "b-init", {{"verb", "look"}, {"life", 1}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*c, 103, "c-init", {{"verb", "look"}, {"life", 1}}, nullptr).value("ok", false));

    // Move Player C to another scene (trail) so C is out of courtyard AOI.
    ASSERT_TRUE(world.life(*c, 103, "c-trail", {{"verb", "trail"}, {"life", 1}}, nullptr).value("ok", false));

    // Player A moves right in courtyard -> should push peer_moved to Player B (conn 102), not C or A.
    std::vector<PeerPush> pushes;
    const auto moved = world.life(*a, 101, "a-right-1", {{"verb", "right"}, {"life", 1}}, nullptr, {}, &pushes);
    ASSERT_TRUE(moved.value("ok", false));
    ASSERT_EQ(pushes.size(), 1u);
    EXPECT_EQ(pushes[0].connection, 102u);
    EXPECT_EQ(pushes[0].event.at("event").get<std::string>(), "peer_moved");
    EXPECT_EQ(pushes[0].event.at("scene").get<std::string>(), "courtyard");
    EXPECT_EQ(pushes[0].event.at("actor_id").get<std::int64_t>(), *a);
    EXPECT_EQ(pushes[0].event.at("name").get<std::string>(), "杨过");
    EXPECT_EQ(pushes[0].event.at("tile").get<std::int64_t>(), 3);
    EXPECT_TRUE(pushes[0].event.contains("weapon"));

    // Idempotent replay of the exact same request must NOT emit duplicate pushes.
    std::vector<PeerPush> replay_pushes;
    const auto replayed = world.life(*a, 101, "a-right-1", {{"verb", "right"}, {"life", 1}}, nullptr, {}, &replay_pushes);
    ASSERT_TRUE(replayed.value("ok", false));
    EXPECT_TRUE(replay_pushes.empty());

    // Move Player A far away (tiles 4 -> 5, distance 3 > visible_radius 2 from B at tile 2): no push at tile 5.
    std::vector<PeerPush> edge_pushes;
    ASSERT_TRUE(world.life(*a, 101, "a-right-2", {{"verb", "right"}, {"life", 1}}, nullptr, {}, &edge_pushes).value("ok", false));
    EXPECT_EQ(edge_pushes.size(), 1u);  // tile 4, distance 2 <= 2
    std::vector<PeerPush> far_pushes;
    ASSERT_TRUE(world.life(*a, 101, "a-right-3", {{"verb", "right"}, {"life", 1}}, nullptr, {}, &far_pushes).value("ok", false));
    EXPECT_TRUE(far_pushes.empty());  // tile 5, distance 3 > 2
}

}  // namespace
