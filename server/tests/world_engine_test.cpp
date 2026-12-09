#include "db_connection.hpp"
#include "idempotency_store.hpp"
#include "quest.hpp"
#include "world_config.hpp"

#ifdef ZHONGNAN_USE_GTEST_COMPAT
#include "gtest_compat.hpp"
#else
#include <gtest/gtest.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

namespace {

using namespace zhongnan;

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

std::string locate_world_config_json() {
#ifdef ZHONGNAN_WORLD_CONFIG_PATH
    if (std::filesystem::exists(ZHONGNAN_WORLD_CONFIG_PATH)) {
        return ZHONGNAN_WORLD_CONFIG_PATH;
    }
#endif
    for (const char* candidate : {
             "data/world_config.json",
             "../data/world_config.json",
             "../../data/world_config.json",
             "../../../data/world_config.json"}) {
        if (std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    return "data/world_config.json";
}

TEST(WorldEngineTest, DefaultDisplayNameVisibleToPeersInSameScene) {
    Quest world(":memory:", 42);
    const auto first = world.guest();
    const auto second = world.guest();
    ASSERT_TRUE(first.value("ok", false));
    ASSERT_TRUE(second.value("ok", false));

    const auto a = world.resume(first.at("token").get<std::string>());
    const auto b = world.resume(second.at("token").get<std::string>());
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());

    // Initial write-path look for both unnamed players in courtyard.
    const auto a_init = world.life(*a, 1, "a-init", {{"verb", "look"}, {"life", 1}}, nullptr);
    const auto b_init = world.life(*b, 2, "b-init", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(a_init.value("ok", false));
    ASSERT_TRUE(b_init.value("ok", false));
    ASSERT_EQ(b_init.at("peers").size(), 1u);
    EXPECT_EQ(b_init.at("peers")[0].at("name").get<std::string>(), "杨过");

    // Steady-state zero-write look fast path must preserve resolved default display name.
    const auto a_look = world.life(*a, 1, "a-look", {{"verb", "look"}, {"life", 1}}, nullptr);
    const auto b_look = world.life(*b, 2, "b-look", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(a_look.value("ok", false));
    ASSERT_TRUE(b_look.value("ok", false));
    ASSERT_EQ(a_look.at("peers").size(), 1u);
    ASSERT_EQ(b_look.at("peers").size(), 1u);
    EXPECT_EQ(a_look.at("peers")[0].at("name").get<std::string>(), "杨过");
    EXPECT_EQ(b_look.at("peers")[0].at("name").get<std::string>(), "杨过");

    // Mutating write path must also keep resolved default display name in presence.
    const auto a_move = world.life(*a, 1, "a-right", {{"verb", "right"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(a_move.value("ok", false));
    const auto b_after_move = world.life(*b, 2, "b-look-2", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(b_after_move.value("ok", false));
    ASSERT_EQ(b_after_move.at("peers").size(), 1u);
    EXPECT_EQ(b_after_move.at("peers")[0].at("name").get<std::string>(), "杨过");

    // Custom name set by player must override default name for peers.
    const auto renamed = world.cultivate(*a, 1, "rename-a", "set_name", {{"name", "临风"}}, nullptr);
    ASSERT_TRUE(renamed.value("ok", false));
    ASSERT_TRUE(world.life(*a, 1, "a-look-renamed", {{"verb", "look"}, {"life", 1}}, nullptr).value("ok", false));
    const auto b_sees_renamed = world.life(*b, 2, "b-look-renamed", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(b_sees_renamed.value("ok", false));
    ASSERT_EQ(b_sees_renamed.at("peers").size(), 1u);
    EXPECT_EQ(b_sees_renamed.at("peers")[0].at("name").get<std::string>(), "临风");

    // Unnamed generation-2 player should appear as "一位旅人" to peers in the same scene.
    ASSERT_TRUE(world.life(*b, 2, "b-trail", {{"verb", "trail"}, {"life", 1}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*b, 2, "b-risk-1", {{"verb", "risk"}, {"life", 1}}, nullptr).value("ok", false));
    const auto reborn = world.life(*b, 2, "b-risk-2", {{"verb", "risk"}, {"life", 1}}, nullptr);
    ASSERT_EQ(reborn.at("life").get<std::int64_t>(), 2);
    auto yard = reborn.at("scene").get<std::string>();
    yard.replace(5, 4, "yard");
    ASSERT_TRUE(world.life(*b, 2, "b-yard", {{"verb", yard}, {"life", 2}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*b, 2, "b-lane", {{"verb", "village_lane"}, {"life", 2}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*b, 2, "b-market", {{"verb", "market"}, {"life", 2}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*b, 2, "b-trail-2", {{"verb", "trail"}, {"life", 2}}, nullptr).value("ok", false));
    ASSERT_TRUE(world.life(*b, 2, "b-court-2", {{"verb", "courtyard"}, {"life", 2}}, nullptr).value("ok", false));

    const auto a_sees_gen2 = world.life(*a, 1, "a-sees-gen2", {{"verb", "look"}, {"life", 1}}, nullptr);
    ASSERT_TRUE(a_sees_gen2.value("ok", false));
    ASSERT_EQ(a_sees_gen2.at("peers").size(), 1u);
    EXPECT_EQ(a_sees_gen2.at("peers")[0].at("name").get<std::string>(), "一位旅人");
}

TEST(WorldEngineTest, IdempotencyStorePrunesExcessRowsKeepingLatestAndMemoryFkSafe) {
    Quest world(":memory:", 42);
    const auto guest = world.guest();
    ASSERT_TRUE(guest.value("ok", false));
    const auto player_id = guest.at("player_id").get<std::int64_t>();

    // Record 4 chat turns that insert FK-referenced rows into quest_memory.
    for (int i = 0; i < 4; ++i) {
        const std::string req_id = "chat-" + std::to_string(i);
        const Json input = {{"npc", "instructor"}, {"message", "请教第" + std::to_string(i) + "问"}};
        const Json reply = {{"reply", "回答第" + std::to_string(i) + "问"}, {"degraded", false}};
        const auto saved = world.finish_chat(player_id, req_id, input, reply);
        ASSERT_TRUE(saved.value("ok", false));
    }
    ASSERT_EQ(world.memory(player_id, "instructor").size(), 4u);

    // Insert 260 non-chat requests directly via IdempotencyStore.
    auto& store = world.idempotency_store();
    {
        DbTransaction tx(world.connection());
        for (int i = 0; i < 260; ++i) {
            const std::string req_id = "req-" + std::to_string(i);
            const Json input = {{"seq", i}};
            const Json response = {{"ok", true}, {"seq", i}};
            store.record(world.connection(), player_id, req_id, "test_op", input, response);
        }
        tx.commit();
    }

    // Explicitly prune to 100 latest rows (FK-referenced chat rows must remain safe).
    {
        DbTransaction tx(world.connection());
        const auto deleted = store.prune_player(world.connection(), player_id, 100);
        tx.commit();
        EXPECT_GT(deleted, 0u);
    }

    // Verify latest 100 requests still replay cleanly.
    for (int i = 160; i < 260; ++i) {
        const std::string req_id = "req-" + std::to_string(i);
        const Json input = {{"seq", i}};
        const auto replayed = store.lookup(world.connection(), player_id, req_id, "test_op", input);
        ASSERT_TRUE(replayed.has_value());
        EXPECT_EQ(replayed->at("seq").get<int>(), i);
    }

    // Verify earliest unreferenced requests were pruned.
    for (int i = 0; i < 10; ++i) {
        const std::string req_id = "req-" + std::to_string(i);
        const Json input = {{"seq", i}};
        EXPECT_FALSE(store.lookup(world.connection(), player_id, req_id, "test_op", input).has_value());
    }

    // Verify all 4 FK-referenced chat rows remain intact in quest_requests and quest_memory.
    for (int i = 0; i < 4; ++i) {
        const std::string req_id = "chat-" + std::to_string(i);
        const Json input = {{"npc", "instructor"}, {"message", "请教第" + std::to_string(i) + "问"}};
        const auto replayed = store.lookup(world.connection(), player_id, req_id, "chat", input);
        ASSERT_TRUE(replayed.has_value());
        EXPECT_EQ(replayed->at("reply").get<std::string>(), "回答第" + std::to_string(i) + "问");
    }
    EXPECT_EQ(world.memory(player_id, "instructor").size(), 4u);

    // Verify total rows for this player is <= 104 (100 latest + 4 FK-protected chat rows).
    CachedStatement count(world.connection(), "SELECT COUNT(*) FROM quest_requests WHERE player = ?");
    count.bind(1, player_id);
    ASSERT_TRUE(count.row());
    EXPECT_LE(count.integer(0), 104);
    EXPECT_GE(count.integer(0), 100);
}

TEST(WorldEngineTest, WorldConfigLoadsJsonAndMatchesBuiltin) {
    const std::string config_path = locate_world_config_json();
    ASSERT_TRUE(std::filesystem::exists(config_path));

    const WorldConfig loaded = WorldConfig::load_from_file(config_path);
    const WorldConfig builtin = WorldConfig::builtin_default();

    EXPECT_EQ(loaded.journey_npcs().size(), 11u);
    EXPECT_EQ(loaded.life_residents().size(), 19u);
    EXPECT_EQ(loaded.scene_default_npcs().size(), 7u);
    EXPECT_EQ(loaded.expansion_links().size(), 7u);

    EXPECT_TRUE(loaded.journey_npcs() == builtin.journey_npcs());
    EXPECT_TRUE(loaded.life_residents() == builtin.life_residents());
    EXPECT_TRUE(loaded.scene_default_npcs() == builtin.scene_default_npcs());
    EXPECT_TRUE(loaded.expansion_links() == builtin.expansion_links());
    EXPECT_TRUE(loaded == builtin);

    // Spot-check key lookup helpers.
    const auto* keeper = loaded.find_life_resident("keeper");
    ASSERT_TRUE(keeper != nullptr);
    EXPECT_TRUE(keeper->movable);
    EXPECT_EQ(keeper->scene, "tomb_room");
    EXPECT_EQ(keeper->tile, 3);

    const auto* instructor = loaded.find_life_resident("instructor");
    ASSERT_TRUE(instructor != nullptr);
    EXPECT_FALSE(instructor->movable);

    const auto default_npc = loaded.default_npc_for_scene("courtyard");
    ASSERT_TRUE(default_npc.has_value());
    EXPECT_EQ(*default_npc, "instructor");

    EXPECT_TRUE(loaded.is_expansion_scene("city_wall"));
    EXPECT_FALSE(loaded.is_expansion_scene("courtyard"));
    const auto exit_tile = loaded.expansion_exit("xiangyang", "city_wall");
    ASSERT_TRUE(exit_tile.has_value());
    EXPECT_EQ(*exit_tile, 5);
}

TEST(WorldEngineTest, TwoLivesCoreRules) {
    Quest world(":memory:", 42);
    const auto first = world.guest();
    const auto second = world.guest();
    const auto a = world.resume(first.at("token").get<std::string>());
    const auto b = world.resume(second.at("token").get<std::string>());
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());

    auto act = [&](const std::optional<std::int64_t>& player, const std::string& key,
                   const std::string& verb, int life = 1) {
        return world.life(*player, player == a ? 1 : 2, key, {{"verb", verb}, {"life", life}}, nullptr);
    };

    ASSERT_TRUE(act(a, "1", "trail").at("ok").get<bool>());
    ASSERT_TRUE(act(b, "1", "trail").at("ok").get<bool>());
    ASSERT_TRUE(act(a, "2", "pick").at("ok").get<bool>());
    ASSERT_TRUE(act(a, "2", "pick").at("ok").get<bool>());
    EXPECT_FALSE(act(b, "2", "pick").at("ok").get<bool>());
    ASSERT_TRUE(act(a, "3", "courtyard").at("ok").get<bool>());
    ASSERT_TRUE(act(a, "4", "learn").at("ok").get<bool>());
    EXPECT_EQ(act(a, "counter-check", "counter").at("error").get<std::string>(), "spar_required");

    const auto start = act(a, "spar-1", "spar");
    ASSERT_TRUE(start.at("ok").get<bool>());
    EXPECT_NE(start.at("stance").get<std::string>(), "");
    const std::string move = start.at("stance").get<std::string>() == "high" ? "duck" : "parry";
    const auto win = act(a, "spar-2", move);
    EXPECT_TRUE(win.at("won").get<bool>());
    EXPECT_EQ(win.at("hp").get<int>(), 2);
    EXPECT_EQ(win.at("life").get<int>(), 1);
    EXPECT_TRUE(act(a, "spar-2", move).at("won").get<bool>());
    EXPECT_FALSE(act(a, "spar-3", move).at("ok").get<bool>());

    ASSERT_TRUE(act(a, "5", "trail").at("ok").get<bool>());
    ASSERT_TRUE(act(a, "6", "risk").at("ok").get<bool>());
    const auto child = act(a, "7", "risk");
    EXPECT_EQ(child.at("life").get<int>(), 2);
    EXPECT_EQ(child.at("herbs").get<int>(), 0);
    EXPECT_EQ(child.at("age").get<int>(), 7);
    EXPECT_EQ(child.at("family").get<int>(), 2);
    EXPECT_EQ(child.at("scene").get<std::string>(), "home_room_2");

    EXPECT_FALSE(act(a, "8", "learn").at("ok").get<bool>());
    EXPECT_FALSE(act(a, "home-1", "home_yard_1", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "home-2", "home_yard_2", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "home-3", "village_lane", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "home-4", "market", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "home-5", "trail", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "home-6", "courtyard", 2).at("ok").get<bool>());
    EXPECT_TRUE(act(a, "9", "watch", 2).at("memory").get<bool>());
    EXPECT_FALSE(act(a, "10", "watch", 2).at("memory").get<bool>());
    EXPECT_EQ(act(b, "3", "look").at("life").get<int>(), 1);

    ASSERT_TRUE(act(a, "rescue-trail", "trail", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "rescue-tomb", "tomb", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "rescue-walk-a", "right", 2).at("ok").get<bool>());
    ASSERT_TRUE(act(a, "rescue-walk-b", "right", 2).at("ok").get<bool>());
    EXPECT_EQ(act(a, "rescue-find", "find_sun", 2).at("rescue").get<std::string>(), "wounded");
    EXPECT_EQ(act(a, "rescue-empty", "rescue_sun", 2).at("error").get<std::string>(), "herb_required");
    ASSERT_TRUE(act(a, "return-trail", "trail", 2).at("ok").get<bool>());
    EXPECT_EQ(act(a, "repeat-risk-a", "risk", 2).at("hp").get<int>(), 1);
    EXPECT_EQ(act(a, "repeat-risk-b", "risk", 2).at("life").get<int>(), 3);
    EXPECT_EQ(act(a, "repeat-risk-c", "risk", 2).at("error").get<std::string>(), "stale_life");
    EXPECT_EQ(act(a, "third", "look", 3).at("life").get<int>(), 3);

    for (int life = 3; life <= 8; ++life) {
        const auto key = std::to_string(life);
        const auto current = act(a, key + "state", "look", life);
        ASSERT_EQ(current.at("life").get<int>(), life);
        ASSERT_EQ(current.at("age").get<int>(), 7);
        auto yard = current.at("scene").get<std::string>();
        yard.replace(5, 4, "yard");
        ASSERT_TRUE(act(a, key + "yard", yard, life).at("ok").get<bool>());
        ASSERT_TRUE(act(a, key + "lane", "village_lane", life).at("ok").get<bool>());
        ASSERT_TRUE(act(a, key + "market", "market", life).at("ok").get<bool>());
        ASSERT_TRUE(act(a, key + "trail", "trail", life).at("ok").get<bool>());
        EXPECT_EQ(act(a, key + "hurt", "risk", life).at("hp").get<int>(), 1);
        EXPECT_EQ(act(a, key + "death", "risk", life).at("life").get<int>(), life + 1);
    }
}

TEST(WorldEngineTest, SchemaV4MigratesToV5PreservingExistingRequests) {
    TempDir temp("schema_v4_to_v5");
    const std::string db_path = temp.file("legacy_v4.sqlite3");
    const std::string token(32, 'a');

    {
        DbConnection legacy(db_path, DbConnection::Mode::read_write);
        legacy.execute(
            "CREATE TABLE quest_players ("
            "id INTEGER PRIMARY KEY, session_token TEXT NOT NULL UNIQUE,"
            "stage INTEGER NOT NULL DEFAULT 0, permit TEXT UNIQUE,"
            "display_name TEXT NOT NULL DEFAULT '');"
            "CREATE TABLE quest_growth ("
            "player INTEGER PRIMARY KEY REFERENCES quest_players(id),"
            "inner_milli INTEGER NOT NULL, outer_skill INTEGER NOT NULL,"
            "elixirs INTEGER NOT NULL, scene TEXT NOT NULL,"
            "has_sword INTEGER NOT NULL, sword_equipped INTEGER NOT NULL, knows_jade INTEGER NOT NULL);"
            "CREATE TABLE quest_requests ("
            "player INTEGER NOT NULL REFERENCES quest_players(id), request_id TEXT NOT NULL,"
            "operation TEXT NOT NULL, input TEXT NOT NULL, response TEXT NOT NULL,"
            "PRIMARY KEY(player, request_id)) WITHOUT ROWID;"
            "CREATE TABLE quest_memory ("
            "seq INTEGER PRIMARY KEY, player INTEGER NOT NULL, npc TEXT NOT NULL,"
            "request_id TEXT NOT NULL, user TEXT NOT NULL, assistant TEXT NOT NULL,"
            "UNIQUE(player, request_id),"
            "FOREIGN KEY(player, request_id) REFERENCES quest_requests(player, request_id));"
            "CREATE TABLE quest_journey (player INTEGER NOT NULL REFERENCES quest_players(id),"
            "event TEXT NOT NULL, PRIMARY KEY(player, event)) WITHOUT ROWID;"
            "PRAGMA user_version = 4;");
        CachedStatement ins_player(legacy, "INSERT INTO quest_players(id, session_token, stage) VALUES (1, ?, 1)");
        ins_player.bind(1, token);
        ins_player.write();

        CachedStatement ins_req(legacy,
            "INSERT INTO quest_requests(player, request_id, operation, input, response) "
            "VALUES (1, 'v4-req', 'learn', '{}', '{\"ok\":true,\"stage\":\"taught\",\"display_name\":\"\"}')");
        ins_req.write();
    }

    Quest migrated(db_path.c_str(), 42);
    {
        CachedStatement ver(migrated.connection(), "PRAGMA user_version");
        ASSERT_TRUE(ver.row());
        EXPECT_EQ(ver.integer(0), 5);
    }

    const auto player_id = migrated.resume(token);
    ASSERT_TRUE(player_id.has_value());
    EXPECT_EQ(*player_id, 1);

    const auto replayed = migrated.replay(1, "v4-req", "learn", Json::object());
    ASSERT_TRUE(replayed.has_value());
    EXPECT_TRUE(replayed->value("ok", false));
    EXPECT_EQ(replayed->value("stage", ""), "taught");
}

TEST(WorldEngineTest, ArbitraryMultiplayerSnapshotAndPeerLeftPush) {
    Quest world(":memory:", 42);
    std::vector<std::int64_t> ids;
    std::vector<std::shared_ptr<std::atomic<std::int64_t>>> closed_flags;
    for (int i = 0; i < 4; ++i) {
        const auto g = world.guest();
        ASSERT_TRUE(g.value("ok", false));
        const auto pid = world.resume(g.at("token").get<std::string>());
        ASSERT_TRUE(pid.has_value());
        ids.push_back(*pid);
        closed_flags.push_back(std::make_shared<std::atomic<std::int64_t>>(0));
    }

    // All 4 players enter courtyard.
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto snap = world.life(ids[i], i + 1, "init-" + std::to_string(i),
                                     {{"verb", "look"}, {"life", 1}}, nullptr, closed_flags[i]);
        ASSERT_TRUE(snap.value("ok", false));
        EXPECT_EQ(snap.at("self_id").get<std::int64_t>(), ids[i]);
    }

    // Player 0 sees 3 peers in courtyard and online_count == 4, with life & age metadata.
    const auto look0 = world.life(ids[0], 1, "look-all", {{"verb", "look"}, {"life", 1}}, nullptr, closed_flags[0]);
    ASSERT_TRUE(look0.value("ok", false));
    EXPECT_EQ(look0.at("self_id").get<std::int64_t>(), ids[0]);
    EXPECT_EQ(look0.at("online_count").get<std::size_t>(), 4u);
    ASSERT_EQ(look0.at("peers").size(), 3u);
    for (const auto& peer : look0.at("peers")) {
        EXPECT_EQ(peer.at("life").get<std::int64_t>(), 1);
        EXPECT_EQ(peer.at("age").get<std::int64_t>(), 15);
    }

    // Move player 3 to trail first.
    ASSERT_TRUE(world.life(ids[3], 4, "p3-trail", {{"verb", "trail"}, {"life", 1}}, nullptr, closed_flags[3]).value("ok", false));

    // Move player 2 from courtyard -> trail and collect AOI pushes.
    std::vector<PeerPush> pushes;
    const auto move2 = world.life(ids[2], 3, "p2-trail", {{"verb", "trail"}, {"life", 1}}, nullptr, closed_flags[2], &pushes);
    ASSERT_TRUE(move2.value("ok", false));
    EXPECT_EQ(move2.at("online_count").get<std::size_t>(), 4u);

    int left_pushes = 0;
    int entered_pushes = 0;
    for (const auto& push : pushes) {
        const auto ev = push.event.at("event").get<std::string>();
        if (ev == "peer_left") {
            EXPECT_EQ(push.event.at("scene").get<std::string>(), "courtyard");
            EXPECT_EQ(push.event.at("actor_id").get<std::int64_t>(), ids[2]);
            EXPECT_TRUE(push.connection == 1u || push.connection == 2u);
            ++left_pushes;
        } else if (ev == "peer_entered") {
            EXPECT_EQ(push.event.at("scene").get<std::string>(), "trail");
            EXPECT_EQ(push.event.at("actor_id").get<std::int64_t>(), ids[2]);
            EXPECT_EQ(push.event.at("life").get<std::int64_t>(), 1);
            EXPECT_EQ(push.event.at("age").get<std::int64_t>(), 15);
            EXPECT_EQ(push.connection, 4u);
            ++entered_pushes;
        }
    }
    EXPECT_EQ(left_pushes, 2);
    EXPECT_EQ(entered_pushes, 1);

    // Disconnect player 3 and verify online_count drops to 3.
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    closed_flags[3]->store(now_ms);
    const auto after_drop = world.life(ids[0], 1, "look-after-drop", {{"verb", "look"}, {"life", 1}}, nullptr, closed_flags[0]);
    ASSERT_TRUE(after_drop.value("ok", false));
    EXPECT_EQ(after_drop.at("online_count").get<std::size_t>(), 3u);
}

}  // namespace
