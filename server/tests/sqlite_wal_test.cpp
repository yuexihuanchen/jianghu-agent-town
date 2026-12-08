#include "db_connection.hpp"
#include "quest.hpp"

#ifdef ZHONGNAN_USE_GTEST_COMPAT
#include "gtest_compat.hpp"
#else
#include <gtest/gtest.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

struct TempDir {
    std::filesystem::path dir;

    explicit TempDir(const char* prefix) {
        static std::atomic<std::uint64_t> counter{0};
        const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::current_path() /
              (std::string(prefix) + "_" + std::to_string(tick) + "_" + std::to_string(++counter));
        std::filesystem::create_directories(dir);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    std::string file(const char* name) const {
        return (dir / name).string();
    }
};

std::string to_lower(std::string value) {
    for (char& ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return value;
}

TEST(SqliteWalTest, FileDatabaseEnablesWalAndNormalSync) {
    TempDir temp("wal_pragma");
    const std::string db_path = temp.file("test.sqlite3");

    {
        zhongnan::DbConnection rw(db_path, zhongnan::DbConnection::Mode::read_write);
        rw.execute("CREATE TABLE probe (id INTEGER PRIMARY KEY, val TEXT NOT NULL);");
        {
            zhongnan::CachedStatement jm(rw, "PRAGMA journal_mode");
            ASSERT_TRUE(jm.row());
            EXPECT_EQ(to_lower(jm.text(0)), "wal");
        }
        {
            zhongnan::CachedStatement sync(rw, "PRAGMA synchronous");
            ASSERT_TRUE(sync.row());
            EXPECT_EQ(sync.integer(0), 1);  // NORMAL == 1
        }
        {
            zhongnan::CachedStatement fk(rw, "PRAGMA foreign_keys");
            ASSERT_TRUE(fk.row());
            EXPECT_EQ(fk.integer(0), 1);
        }

        zhongnan::DbConnection ro(db_path, zhongnan::DbConnection::Mode::read_only);
        {
            zhongnan::CachedStatement qo(ro, "PRAGMA query_only");
            ASSERT_TRUE(qo.row());
            EXPECT_EQ(qo.integer(0), 1);
        }
        EXPECT_THROW(ro.execute("INSERT INTO probe(id, val) VALUES (1, 'nope')"), std::runtime_error);
    }
}

TEST(SqliteWalTest, PreparedStatementCacheReusesAndResetsCleanly) {
    zhongnan::DbConnection conn(":memory:", zhongnan::DbConnection::Mode::read_write);
    conn.execute("CREATE TABLE kv (k INTEGER PRIMARY KEY, v TEXT NOT NULL);");

    for (int i = 0; i < 50; ++i) {
        zhongnan::CachedStatement ins(conn, "INSERT INTO kv(k, v) VALUES (?, ?)");
        ins.bind(1, i);
        ins.bind(2, "value_" + std::to_string(i));
        ins.write();
    }
    EXPECT_EQ(conn.cached_statement_count(), 1u);

    for (int i = 0; i < 50; ++i) {
        zhongnan::CachedStatement sel(conn, "SELECT v FROM kv WHERE k = ?");
        sel.bind(1, i);
        ASSERT_TRUE(sel.row());
        EXPECT_EQ(sel.text(0), "value_" + std::to_string(i));
        EXPECT_FALSE(sel.row());
    }
    {
        zhongnan::CachedStatement missing(conn, "SELECT v FROM kv WHERE k = ?");
        missing.bind(1, 9999);
        EXPECT_FALSE(missing.row());
    }
    EXPECT_EQ(conn.cached_statement_count(), 2u);

    // Partial iteration must reset cleanly on destruction so no cursor stays open.
    {
        zhongnan::CachedStatement partial(conn, "SELECT k FROM kv ORDER BY k");
        ASSERT_TRUE(partial.row());
        EXPECT_EQ(partial.integer(0), 0);
    }
    {
        zhongnan::CachedStatement partial_again(conn, "SELECT k FROM kv ORDER BY k");
        ASSERT_TRUE(partial_again.row());
        EXPECT_EQ(partial_again.integer(0), 0);
    }
    EXPECT_EQ(conn.cached_statement_count(), 3u);
}

TEST(SqliteWalTest, ReentrantCachedStatementWithIdenticalSql) {
    zhongnan::DbConnection conn(":memory:", zhongnan::DbConnection::Mode::read_write);
    conn.execute("CREATE TABLE items (grp INTEGER NOT NULL, val INTEGER NOT NULL);");
    for (int g = 1; g <= 2; ++g) {
        for (int v = 1; v <= 3; ++v) {
            zhongnan::CachedStatement ins(conn, "INSERT INTO items(grp, val) VALUES (?, ?)");
            ins.bind(1, g);
            ins.bind(2, g * 10 + v);
            ins.write();
        }
    }

    const char* query_sql = "SELECT val FROM items WHERE grp = ? ORDER BY val";
    std::vector<std::pair<std::int64_t, std::int64_t>> pairs;
    {
        zhongnan::CachedStatement outer(conn, query_sql);
        outer.bind(1, 1);
        while (outer.row()) {
            const auto outer_val = outer.integer(0);
            zhongnan::CachedStatement inner(conn, query_sql);
            inner.bind(1, 2);
            while (inner.row()) {
                pairs.emplace_back(outer_val, inner.integer(0));
            }
        }
    }

    ASSERT_EQ(pairs.size(), 9u);
    EXPECT_EQ(pairs.front().first, 11);
    EXPECT_EQ(pairs.front().second, 21);
    EXPECT_EQ(pairs.back().first, 13);
    EXPECT_EQ(pairs.back().second, 23);

    // After both statements destruct, the cached entry must be reusable cleanly.
    const auto cached_before = conn.cached_statement_count();
    {
        zhongnan::CachedStatement reuse(conn, query_sql);
        reuse.bind(1, 1);
        ASSERT_TRUE(reuse.row());
        EXPECT_EQ(reuse.integer(0), 11);
    }
    EXPECT_EQ(conn.cached_statement_count(), cached_before);
}

TEST(SqliteWalTest, SteadyStateLookDoesNotWriteDatabase) {
    TempDir temp("wal_look");
    const std::string db_path = temp.file("world.sqlite3");

    zhongnan::Quest quest(db_path.c_str(), 42);
    const auto guest = quest.guest();
    ASSERT_TRUE(guest.value("ok", false));
    const auto player_id = guest.at("player_id").get<std::int64_t>();

    // First look initializes life_actor and life_position rows.
    const auto first = quest.life(player_id, 10, "look-init", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(first.value("ok", false));
    EXPECT_EQ(first.at("life").get<std::int64_t>(), 1);
    EXPECT_EQ(first.at("scene").get<std::string>(), "courtyard");
    EXPECT_EQ(first.at("tile").get<std::int64_t>(), 2);
    EXPECT_EQ(first.at("revision").get<std::int64_t>(), 0);

    const int changes_before = quest.total_changes();
    for (int i = 0; i < 100; ++i) {
        const auto snap = quest.life(player_id, 10, "look-" + std::to_string(i),
                                     {{"verb", "look"}, {"life", 1}}, nullptr);
        ASSERT_TRUE(snap.value("ok", false));
        EXPECT_EQ(snap.at("life").get<std::int64_t>(), 1);
        EXPECT_EQ(snap.at("scene").get<std::string>(), "courtyard");
        EXPECT_EQ(snap.at("tile").get<std::int64_t>(), 2);
        EXPECT_EQ(snap.at("revision").get<std::int64_t>(), 0);
        EXPECT_TRUE(snap.contains("jade_step"));
        EXPECT_TRUE(snap.contains("weapons"));
        EXPECT_TRUE(snap.contains("peers"));
        EXPECT_TRUE(snap.contains("world_step_us"));
    }
    EXPECT_EQ(quest.total_changes(), changes_before);

    // Session superseding still enforced on steady-state look.
    const auto stale = quest.life(player_id, 9, "look-old", {{"verb", "look"}, {"life", 1}}, nullptr);
    EXPECT_FALSE(stale.value("ok", true));
    EXPECT_EQ(stale.value("error", ""), "session_superseded");

    // Mutating verb persists and advances state, then steady-state look stays zero-write.
    const auto moved = quest.life(player_id, 10, "move-1", {{"verb", "right"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(moved.value("ok", false));
    EXPECT_EQ(moved.at("tile").get<std::int64_t>(), 3);
    EXPECT_EQ(moved.at("revision").get<std::int64_t>(), 1);
    const int changes_after_move = quest.total_changes();
    EXPECT_GT(changes_after_move, changes_before);

    const auto after = quest.life(player_id, 10, "look-after", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(after.value("ok", false));
    EXPECT_EQ(after.at("tile").get<std::int64_t>(), 3);
    EXPECT_EQ(after.at("revision").get<std::int64_t>(), 1);
    EXPECT_EQ(quest.total_changes(), changes_after_move);
}

TEST(SqliteWalTest, ConcurrentReadNotBlockedByWriteCommits) {
    TempDir temp("wal_concurrent");
    const std::string db_path = temp.file("concurrent.sqlite3");

    {
        zhongnan::Quest quest(db_path.c_str(), 42);
        const auto guest = quest.guest();
        ASSERT_TRUE(guest.value("ok", false));
        const auto player_id = guest.at("player_id").get<std::int64_t>();
        const auto token = guest.at("token").get<std::string>();
        ASSERT_TRUE(quest.life(player_id, 1, "init", {{"verb", "look"}, {"life", 1}}, nullptr).value("ok", false));

        std::atomic<bool> start{false};
        std::atomic<int> write_ok{0};
        std::atomic<int> write_errors{0};
        std::atomic<int> read_ok{0};
        std::atomic<int> read_errors{0};

        std::vector<double> reader_latencies[2];
        reader_latencies[0].reserve(250);
        reader_latencies[1].reserve(250);

        std::thread writer([&] {
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            for (int i = 0; i < 50; ++i) {
                try {
                    if (quest.record_probe("probe-" + std::to_string(i), "ok")) {
                        ++write_ok;
                    } else {
                        ++write_errors;
                    }
                } catch (...) {
                    ++write_errors;
                }
            }
        });

        auto reader_fn = [&](int idx) {
            try {
                zhongnan::DbConnection ro(db_path, zhongnan::DbConnection::Mode::read_only);
                while (!start.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                for (int i = 0; i < 250; ++i) {
                    const auto t0 = std::chrono::steady_clock::now();
                    const auto state = zhongnan::Quest::state_on(ro, player_id);
                    const auto resumed = zhongnan::Quest::resume_on(ro, token);
                    const auto guide = zhongnan::Quest::life_guide_on(ro, player_id);
                    const auto elapsed_ms =
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    reader_latencies[idx].push_back(elapsed_ms);
                    if (state.value("ok", false) && resumed == player_id && guide.value("ok", false)) {
                        ++read_ok;
                    } else {
                        ++read_errors;
                    }
                }
            } catch (...) {
                ++read_errors;
            }
        };

        std::thread reader0(reader_fn, 0);
        std::thread reader1(reader_fn, 1);

        start.store(true, std::memory_order_release);
        writer.join();
        reader0.join();
        reader1.join();

        EXPECT_EQ(write_errors.load(), 0);
        EXPECT_EQ(write_ok.load(), 50);
        EXPECT_EQ(read_errors.load(), 0);
        EXPECT_EQ(read_ok.load(), 500);

        std::vector<double> all_latencies;
        all_latencies.reserve(500);
        all_latencies.insert(all_latencies.end(), reader_latencies[0].begin(), reader_latencies[0].end());
        all_latencies.insert(all_latencies.end(), reader_latencies[1].begin(), reader_latencies[1].end());
        ASSERT_EQ(all_latencies.size(), 500u);
        std::sort(all_latencies.begin(), all_latencies.end());
        const double p99_ms = all_latencies[494];
        std::cout << "Concurrent read P99 (3 queries/iter): " << p99_ms << " ms\n";
        EXPECT_LT(p99_ms, 50.0);
    }
}

}  // namespace
