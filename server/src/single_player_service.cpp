#include "single_player_service.hpp"
#include "request_control.hpp"

#include <sqlite3.h>
#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <stdlib.h>
#else
#include <sys/random.h>
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <system_error>

namespace zhongnan {
namespace {

constexpr int untrained = 0;
constexpr int taught = 1;
constexpr int qualified = 2;
constexpr int permit_issued = 3;
constexpr int tomb_verified = 4;
constexpr int memory_limit = 4;
constexpr int inner_required = 30;
constexpr int outer_required = 20;
constexpr int milli_per_point = 1000;
constexpr int inner_cap = 100 * milli_per_point;
constexpr int outer_cap = 100;
constexpr int elixir_bonus = 12 * milli_per_point;
// Leave time for a slow chat turn on the client's single serialized connection.
constexpr auto training_lease = std::chrono::seconds(25);
constexpr std::array<const char*, 5> stages{
    "untrained", "taught", "qualified", "permit_issued", "tomb_verified"
};

constexpr std::array<std::string_view, 4> remote_places{
    "huashan", "jueqing_valley", "xiangyang", "peach_island"
};

struct Journey {
    std::string_view scene;
    std::string_view start;
    std::string_view checkpoint;
    std::string_view finish;
    const char* started;
    const char* checked;
    const char* finished;
};

constexpr std::array<Journey, 5> journeys{{
    {"huashan", "watch_duel", "", "show_form", "你看清了华山前辈推演招式的节奏。", "",
        "欧阳锋指点你一式伏身运劲，解锁华山掌式。外功 +5。"},
    {"jueqing_valley", "help_traveler", "", "ask_herbs", "你扶伤者离开了情花径。", "",
        "公孙绿萼谢你照顾伤者，指出绕开情花的药径。外功 +5。"},
    {"xiangyang", "take_medicine", "inspect_medicine", "deliver_medicine", "郭靖请你携药箱到医棚核对。", "医棚点验了药箱，可去交给黄蓉。",
        "黄蓉收下药箱，让医棚先给伤者用药。外功 +5。"},
    {"peach_island", "read_landmark", "read_stele", "explain_path", "艄公让你留意林口那方刻石。", "你辨出了刻石所指的岔路。",
        "黄药师听完你辨路的过程，指点了一式身法。外功 +5。"},
    {"market", "take_errand", "find_manifest", "report_errand", "脚夫请你找回落在货架边的单子。", "你找到了夹在货箱间的货单。",
        "行商收回货单，向你道谢。外功 +5。"}
}};

Json error(const char* code) {
    return {{"ok", false}, {"error", code}};
}

bool admit(RequestControl* control) {
    return control == nullptr || control->begin_commit();
}

std::string string_field(const Json& object, const char* key) {
    const auto field = object.find(key);
    if (field == object.end() || !field->is_string()) return {};
    return field->get<std::string>();
}

std::string make_token() {
    std::array<unsigned char, 16> bytes{};
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        throw std::runtime_error("BCryptGenRandom failed");
    }
#elif defined(__APPLE__)
    arc4random_buf(bytes.data(), bytes.size());
#else
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto count = getrandom(bytes.data() + offset, bytes.size() - offset, 0);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) throw std::system_error(errno, std::generic_category(), "getrandom");
        if (count == 0) throw std::runtime_error("getrandom returned no bytes");
        offset += static_cast<std::size_t>(count);
    }
#endif
    constexpr char digits[] = "0123456789abcdef";
    std::string token;
    token.reserve(bytes.size() * 2);
    for (const auto byte : bytes) {
        token += digits[byte >> 4];
        token += digits[byte & 15];
    }
    return token;
}

struct Player {
    int stage;
    std::string permit;
    std::string display_name;
};

std::vector<std::string> load_events(DbConnection& database, std::int64_t id) {
    CachedStatement query(database, "SELECT event FROM quest_journey WHERE player = ? ORDER BY event");
    query.bind(1, id);
    std::vector<std::string> events;
    while (query.row()) events.push_back(query.text(0));
    return events;
}

Growth load_growth(DbConnection& database, std::int64_t id, const Player& player) {
    auto events = load_events(database, id);
    CachedStatement query(database,
        "SELECT inner_milli, outer_skill, elixirs, scene, has_sword, sword_equipped, knows_jade, "
        "EXISTS(SELECT 1 FROM quest_journey WHERE player = quest_growth.player AND event = 'show_form') "
        "FROM quest_growth WHERE player = ?");
    query.bind(1, id);
    if (!query.row()) {
        return Growth{0, player.stage >= qualified ? 10 : 0, 1, "courtyard",
                      false, false, false, false, std::move(events)};
    }
    return Growth{static_cast<int>(query.integer(0)), static_cast<int>(query.integer(1)),
                  static_cast<int>(query.integer(2)), query.text(3),
                  query.integer(4) != 0, query.integer(5) != 0, query.integer(6) != 0,
                  query.integer(7) != 0, std::move(events)};
}

void save_growth(DbConnection& database, std::int64_t id, const Growth& growth) {
    CachedStatement update(database,
        "INSERT INTO quest_growth(player, inner_milli, outer_skill, elixirs, scene, has_sword, sword_equipped, knows_jade) VALUES (?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(player) DO UPDATE SET inner_milli = excluded.inner_milli, "
        "outer_skill = excluded.outer_skill, elixirs = excluded.elixirs, scene = excluded.scene, "
        "has_sword = excluded.has_sword, sword_equipped = excluded.sword_equipped, knows_jade = excluded.knows_jade");
    update.bind(1, id);
    update.bind(2, growth.inner_milli);
    update.bind(3, growth.outer);
    update.bind(4, growth.elixirs);
    update.bind(5, growth.scene);
    update.bind(6, growth.has_sword);
    update.bind(7, growth.sword_equipped);
    update.bind(8, growth.knows_jade);
    update.write();
}

std::optional<Player> load_player(DbConnection& database, std::int64_t player) {
    CachedStatement query(database, "SELECT stage, permit, display_name FROM quest_players WHERE id = ?");
    query.bind(1, player);
    if (!query.row()) return std::nullopt;
    return Player{static_cast<int>(query.integer(0)), query.text(1), query.text(2)};
}

Json state_reply(const Player& player, bool include_permit) {
    Json response = {{"ok", true}, {"stage", stages.at(player.stage)}, {"display_name", player.display_name}};
    if (include_permit && !player.permit.empty()) response["permit"] = player.permit;
    return response;
}

void change_stage(DbConnection& database, std::int64_t id, Player& player, int next) {
    CachedStatement update(database, "UPDATE quest_players SET stage = ? WHERE id = ? AND stage = ?");
    update.bind(1, next);
    update.bind(2, id);
    update.bind(3, player.stage);
    update.write();
    if (database.changes() != 1) throw std::runtime_error("unexpected stage transition");
    player.stage = next;
}

void issue_permit(DbConnection& database, std::int64_t id, Player& player) {
    const auto permit = make_token();
    CachedStatement update(database,
        "UPDATE quest_players SET stage = ?, permit = ? "
        "WHERE id = ? AND stage = ? AND permit IS NULL");
    update.bind(1, permit_issued);
    update.bind(2, permit);
    update.bind(3, id);
    update.bind(4, qualified);
    update.write();
    if (database.changes() != 1) throw std::runtime_error("unexpected permit transition");
    player.stage = permit_issued;
    player.permit = permit;
}

Json apply_action(DbConnection& database, std::int64_t id, Player& player,
                  const std::string& op, const Json& input) {
    if (op == "learn") {
        if (player.stage == untrained) change_stage(database, id, player, taught);
        return state_reply(player, true);
    }
    if (op == "practice") {
        if (player.stage < taught) return error("training_required");
        const auto moves = input.find("moves");
        if (moves == input.end() || *moves != Json::array({"left", "right", "confirm"})) {
            return error("invalid_moves");
        }
        if (player.stage == taught) change_stage(database, id, player, qualified);
        return state_reply(player, true);
    }
    if (op == "verify") {
        const auto permit = string_field(input, "permit");
        if (player.stage < permit_issued || permit.empty() || permit != player.permit) {
            return error("invalid_permit");
        }
        if (player.stage == permit_issued) change_stage(database, id, player, tomb_verified);
        return state_reply(player, true);
    }
    return error("invalid_operation");
}

const char* training_reply(const Player& player) {
    constexpr std::array<const char*, 5> replies{
        "请先到练武坪受教。", "已受教，请依次按左、右、确认。",
        "试练已合格，可向教习请取试帖。", "试帖已发，可携帖往古墓拜访。", "墓口已经查验通过。"
    };
    return replies.at(player.stage);
}

std::string training_guidance(const Player& player, const Growth& growth) {
    if (player.stage == untrained) return "先向师父请教重阳剑法。";
    if (player.stage == taught) return "按左、右、确认完成重阳剑法试练。";
    if (player.stage == qualified) return "试练已合格，向师父请取试帖。";
    if (growth.scene == "courtyard") return "可从全真教内院南侧的山门出山。";
    if (growth.scene == "trail") return "沿山门外驿道左行可去活死人墓，右行可往山下市街。";
    if (growth.scene == "market") return "可从山下市街返回山门外驿道。";
    if (player.stage == permit_issued) return "向古墓守门人出示试帖。";
    return "可从活死人墓返回山门外驿道。";
}

int schema_version(DbConnection& database) {
    CachedStatement version(database, "PRAGMA user_version");
    if (!version.row()) database.throw_last_error();
    return static_cast<int>(version.integer(0));
}

void migrate_growth(DbConnection& database) {
    {
        CachedStatement version(database, "PRAGMA user_version");
        if (!version.row()) database.throw_last_error();
        if (version.integer(0) >= 1) return;
    }
    bool has_growth;
    {
        CachedStatement existing(database,
            "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'quest_growth'");
        has_growth = existing.row();
    }
    // SQLite cannot change a CHECK constraint with ALTER COLUMN.
    database.execute(
        "CREATE TABLE quest_growth_next ("
        "player INTEGER PRIMARY KEY REFERENCES quest_players(id),"
        "inner_milli INTEGER NOT NULL CHECK(inner_milli BETWEEN 0 AND 100000),"
        "outer_skill INTEGER NOT NULL CHECK(outer_skill BETWEEN 0 AND 100),"
        "elixirs INTEGER NOT NULL CHECK(elixirs BETWEEN 0 AND 1),"
        "scene TEXT NOT NULL CHECK(scene IN ('courtyard', 'trail', 'tomb', 'market')));");
    if (has_growth) {
        database.execute("INSERT INTO quest_growth_next SELECT player, inner_milli, outer_skill, elixirs, scene "
                         "FROM quest_growth; DROP TABLE quest_growth;");
    }
    database.execute("ALTER TABLE quest_growth_next RENAME TO quest_growth; PRAGMA user_version = 1;");
}

bool valid_name(const std::string& name) {
    if (name.empty() || name.size() > 48 || name.front() == ' ' || name.back() == ' ' ||
        name.find("　") != std::string::npos) return false;
    int length = 0;
    // The JSON parser has already verified UTF-8.
    for (unsigned char byte : name) {
        if (byte < 32 || byte == 127) return false;
        if ((byte & 0xc0) != 0x80) ++length;
    }
    return length <= 12;
}

Json record_milestone(DbConnection& database, std::int64_t player, Growth& growth,
                      const std::string& event, int outer_bonus,
                      const char* already_msg, const char* reward_msg) {
    if (!SinglePlayerService::record_journey_event(database, player, event))
        return {{"ok", true}, {"event_reply", already_msg}};
    growth.events.push_back(event);
    growth.outer = std::min(outer_cap, growth.outer + outer_bonus);
    return {{"ok", true}, {"event_reply", reward_msg}};
}

}  // namespace

Json Growth::snapshot(bool meditating) const {
    const int inner = inner_milli / milli_per_point;
    return {{"inner", inner}, {"outer", outer}, {"power", inner + outer}, {"elixirs", elixirs},
            {"meditating", meditating}, {"can_travel", true}, {"has_sword", has_sword},
            {"sword_equipped", sword_equipped}, {"knows_jade", knows_jade},
            {"knows_huashan", knows_huashan}, {"scene", scene}, {"events", events},
            {"inner_required", inner_required}, {"outer_required", outer_required}};
}

SinglePlayerService::SinglePlayerService(DbConnection& db, const WorldConfig& config,
                                         IdempotencyStore& idempotency)
    : db_(db), config_(config), idempotency_(idempotency) {}

void SinglePlayerService::init_schema(DbConnection& db, std::optional<std::uint32_t> world_seed) {
    DbTransaction schema(db);
    db.execute(
        "CREATE TABLE IF NOT EXISTS smoke_requests ("
        "id TEXT PRIMARY KEY, agent_reply TEXT NOT NULL) WITHOUT ROWID;"
        "CREATE TABLE IF NOT EXISTS quest_players ("
        "id INTEGER PRIMARY KEY, session_token TEXT NOT NULL UNIQUE,"
        "stage INTEGER NOT NULL DEFAULT 0 CHECK(stage BETWEEN 0 AND 4),"
        "permit TEXT UNIQUE, CHECK((stage < 3 AND permit IS NULL) OR (stage >= 3 AND permit IS NOT NULL)));"
        "CREATE TABLE IF NOT EXISTS quest_requests ("
        "player INTEGER NOT NULL REFERENCES quest_players(id), request_id TEXT NOT NULL,"
        "operation TEXT NOT NULL, input TEXT NOT NULL, response TEXT NOT NULL,"
        "PRIMARY KEY(player, request_id)) WITHOUT ROWID;"
        "CREATE TABLE IF NOT EXISTS quest_memory ("
        "seq INTEGER PRIMARY KEY, player INTEGER NOT NULL, npc TEXT NOT NULL,"
        "request_id TEXT NOT NULL, user TEXT NOT NULL, assistant TEXT NOT NULL,"
        "UNIQUE(player, request_id),"
        "FOREIGN KEY(player, request_id) REFERENCES quest_requests(player, request_id));"
        "CREATE INDEX IF NOT EXISTS quest_memory_scope ON quest_memory(player, npc, seq);");
    migrate_growth(db);
    if (schema_version(db) == 1) {
        db.execute("ALTER TABLE quest_growth ADD COLUMN has_sword INTEGER NOT NULL DEFAULT 0;"
                   "ALTER TABLE quest_growth ADD COLUMN sword_equipped INTEGER NOT NULL DEFAULT 0;"
                   "ALTER TABLE quest_growth ADD COLUMN knows_jade INTEGER NOT NULL DEFAULT 0;"
                   "PRAGMA user_version = 2;");
    }
    if (schema_version(db) == 2) {
        db.execute("ALTER TABLE quest_growth ADD COLUMN in_chamber INTEGER NOT NULL DEFAULT 0;"
                   "PRAGMA user_version = 3;");
    }
    if (schema_version(db) == 3) {
        db.execute("ALTER TABLE quest_players ADD COLUMN display_name TEXT NOT NULL DEFAULT '';"
                   "ALTER TABLE quest_growth RENAME TO quest_growth_legacy;"
                   "CREATE TABLE quest_growth (player INTEGER PRIMARY KEY REFERENCES quest_players(id),"
                   "inner_milli INTEGER NOT NULL CHECK(inner_milli BETWEEN 0 AND 100000),"
                   "outer_skill INTEGER NOT NULL CHECK(outer_skill BETWEEN 0 AND 100),"
                   "elixirs INTEGER NOT NULL CHECK(elixirs BETWEEN 0 AND 1), scene TEXT NOT NULL,"
                   "has_sword INTEGER NOT NULL, sword_equipped INTEGER NOT NULL, knows_jade INTEGER NOT NULL);"
                   "INSERT INTO quest_growth SELECT player, inner_milli, outer_skill, elixirs,"
                   "CASE WHEN in_chamber = 1 THEN 'tomb_room' ELSE scene END,"
                   "has_sword, sword_equipped, knows_jade FROM quest_growth_legacy;"
                   "DROP TABLE quest_growth_legacy;"
                   "CREATE TABLE quest_journey (player INTEGER NOT NULL REFERENCES quest_players(id),"
                   "event TEXT NOT NULL, PRIMARY KEY(player,event)) WITHOUT ROWID;"
                   "PRAGMA user_version = 4;");
    }
    if (schema_version(db) == 4) {
        db.execute("ALTER TABLE quest_requests ADD COLUMN seq INTEGER NOT NULL DEFAULT 0;"
                   "CREATE INDEX IF NOT EXISTS quest_requests_player_seq ON quest_requests(player, seq);"
                   "PRAGMA user_version = 5;");
    }
    db.execute("CREATE TABLE IF NOT EXISTS life_world(id INTEGER PRIMARY KEY,elapsed INTEGER NOT NULL,ripe INTEGER NOT NULL);"
               "INSERT OR IGNORE INTO life_world VALUES(1,0,0);"
               "CREATE TABLE IF NOT EXISTS life_actor(player INTEGER PRIMARY KEY, life INTEGER DEFAULT 1,"
               "age_ms INTEGER DEFAULT 0, scene TEXT DEFAULT 'courtyard', herbs INTEGER DEFAULT 0,"
               "coins INTEGER DEFAULT 0,hp INTEGER DEFAULT 2,sword INTEGER DEFAULT 0,fragment INTEGER DEFAULT 0,"
               "family INTEGER DEFAULT 0,helped INTEGER DEFAULT 0);");
    db.execute("CREATE TABLE IF NOT EXISTS life_position(player INTEGER PRIMARY KEY, tile INTEGER NOT NULL DEFAULT 2,"
               "revision INTEGER NOT NULL DEFAULT 0);");
    db.execute("CREATE TABLE IF NOT EXISTS life_random(id INTEGER PRIMARY KEY, value INTEGER NOT NULL);"
               "CREATE TABLE IF NOT EXISTS life_spar(player INTEGER PRIMARY KEY, stance TEXT NOT NULL);");
    {
        CachedStatement seed(db, "INSERT OR IGNORE INTO life_random VALUES(1,?)");
        std::uint32_t initial_seed = 0;
        if (world_seed) initial_seed = *world_seed;
        else sqlite3_randomness(sizeof(initial_seed), &initial_seed);
        seed.bind(1, initial_seed);
        seed.write();
    }
    db.execute("CREATE TABLE IF NOT EXISTS life_journey(player INTEGER NOT NULL, event TEXT NOT NULL,"
               "life INTEGER NOT NULL, PRIMARY KEY(player,life,event));");
    db.execute("CREATE TABLE IF NOT EXISTS life_appointments(player INTEGER NOT NULL,life INTEGER NOT NULL,"
               "event TEXT NOT NULL,due INTEGER NOT NULL,PRIMARY KEY(player,life,event));"
               "CREATE TABLE IF NOT EXISTS sun_event(id INTEGER PRIMARY KEY,outcome TEXT NOT NULL,deadline INTEGER NOT NULL,"
               "rescuer INTEGER,rescuer_life INTEGER,rescuer_name TEXT,reporter TEXT);"
               "INSERT OR IGNORE INTO sun_event(id,outcome,deadline) VALUES(1,'unseen',0);"
               "CREATE TABLE IF NOT EXISTS life_weapons(id TEXT PRIMARY KEY,name TEXT NOT NULL,scene TEXT NOT NULL,"
               "tile INTEGER NOT NULL,owner INTEGER,life INTEGER DEFAULT 0,equipped INTEGER DEFAULT 0);"
               "INSERT OR IGNORE INTO life_weapons(id,name,scene,tile) VALUES"
               "('wood','木剑','courtyard',2),('sword','铁剑','market',3),('sabre','单刀','market',3),"
               "('spear','长枪','xiangyang',1),('heavy','玄铁重剑','sword_tomb',4),"
               "('wall_spear','守城长枪','city_wall',2);"
               "CREATE INDEX IF NOT EXISTS life_weapon_floor ON life_weapons(scene,tile) WHERE owner IS NULL;"
               "CREATE INDEX IF NOT EXISTS life_weapon_owner ON life_weapons(owner,life) WHERE owner IS NOT NULL;"
               "CREATE TABLE IF NOT EXISTS life_siege(id INTEGER PRIMARY KEY,started INTEGER DEFAULT -1,"
               "aid INTEGER DEFAULT 0,supply INTEGER DEFAULT 0,guard INTEGER DEFAULT 0);"
               "INSERT OR IGNORE INTO life_siege(id) VALUES(1);");
    schema.commit();
}

std::optional<std::int64_t> SinglePlayerService::resume_on(DbConnection& conn, const std::string& token) {
    if (token.size() != 32 || token.find_first_not_of("0123456789abcdef") != std::string::npos) {
        return std::nullopt;
    }
    CachedStatement query(conn, "SELECT id FROM quest_players WHERE session_token = ?");
    query.bind(1, token);
    if (!query.row()) return std::nullopt;
    return query.integer(0);
}

Json SinglePlayerService::state_on(DbConnection& conn, std::int64_t id) {
    const auto player = load_player(conn, id);
    if (!player) return error("invalid_session");
    return state_reply(*player, true);
}

bool SinglePlayerService::is_remote_scene(std::string_view scene) {
    return std::find(remote_places.begin(), remote_places.end(), scene) != remote_places.end();
}

bool SinglePlayerService::is_adjacent_scene(const std::string& from, const std::string& to) {
    if (is_remote_scene(from) || is_remote_scene(to))
        return from == to || (from == "market" && is_remote_scene(to)) || (to == "market" && is_remote_scene(from));
    if (from == "tomb_room" || to == "tomb_room")
        return from == to || from == "tomb" || to == "tomb";
    return from == to || from == "trail" || to == "trail";
}

bool SinglePlayerService::has_journey_event(DbConnection& db, std::int64_t player,
                                            std::string_view event, std::int64_t life) {
    CachedStatement check(db, life ? "SELECT 1 FROM life_journey WHERE player=? AND event=? AND life=?"
                                   : "SELECT 1 FROM quest_journey WHERE player=? AND event=?");
    check.bind(1, player);
    check.bind(2, std::string(event));
    if (life) check.bind(3, life);
    return check.row();
}

bool SinglePlayerService::record_journey_event(DbConnection& db, std::int64_t player,
                                               const std::string& event, std::int64_t life) {
    CachedStatement insert(db, life ? "INSERT OR IGNORE INTO life_journey(player,event,life) VALUES (?,?,?)"
                                    : "INSERT OR IGNORE INTO quest_journey(player,event) VALUES (?,?)");
    insert.bind(1, player);
    insert.bind(2, event);
    if (life) insert.bind(3, life);
    insert.write();
    return db.changes() != 0;
}

Json SinglePlayerService::journey_action(DbConnection& database, std::int64_t player,
                                         Growth& growth, const std::string& event, std::int64_t life) {
    if (!life && growth.scene == "courtyard" && event == "courtyard_duel") {
        return record_milestone(database, player, growth, event, 5,
            "明远师兄的切磋之胜已记在手札上。",
            "你与明远师兄切磋得胜，剑意更纯。外功 +5。");
    }
    if (!life && growth.scene == "market" && event == "defeat_wheel_master") {
        return record_milestone(database, player, growth, event, 10,
            "金轮法王败走之事已载入手札。",
            "你力克金轮法王，终南山下威名远扬！全篇主线已通，江湖任你逍遥。外功 +10。");
    }
    if (growth.scene == "jueqing_valley" && event == "valley_gate") {
        if (record_journey_event(database, player, event, life))
            growth.events.push_back(event);
        const bool know_path = has_journey_event(database, player, "ask_herbs", life);
        return {{"ok", true}, {"follow_herb_path", know_path},
                {"event_reply", know_path ? "循绿萼所指的药径绕过情花。" : "公孙止拦在门前：内院谢绝访客。"}};
    }
    const auto it = std::find_if(journeys.begin(), journeys.end(), [&](const Journey& journey) {
        return journey.scene == growth.scene;
    });
    if (it == journeys.end() || event.empty() ||
        (event != it->start && event != it->finish && event != it->checkpoint)) {
        return error("journey_unavailable");
    }
    const bool finishing = event == it->finish;
    if (event != it->start) {
        const auto requirement = finishing && !it->checkpoint.empty() ? it->checkpoint : it->start;
        if (!has_journey_event(database, player, requirement, life)) return error("journey_prerequisite");
    }
    if (!record_journey_event(database, player, event, life))
        return {{"ok", true}, {"event_reply", "这件事已经记在手札上。"}};
    growth.events.push_back(event);
    if (finishing) growth.outer = std::min(outer_cap, growth.outer + 5);
    if (event == "show_form") growth.knows_huashan = true;
    auto message = std::string(finishing ? it->finished : (event == it->start ? it->started : it->checked));
    if (life && finishing) {
        const auto reward = message.find("外功 +5");
        if (reward != std::string::npos) message.erase(reward);
        if (event == "show_form") message = "欧阳锋看过你代演的一式，纠正了伏身时的运劲。";
        message += " 获得五枚铜钱。";
        return {{"ok", true}, {"event_reply", message}, {"completed", true}};
    }
    return {{"ok", true}, {"event_reply", message}};
}

void SinglePlayerService::save_dialogue(DbConnection& database, std::int64_t player,
                                        const std::string& id, const std::string& npc,
                                        const std::string& user, const std::string& assistant) {
    CachedStatement insert(database,
        "INSERT INTO quest_memory(player, npc, request_id, user, assistant) VALUES (?, ?, ?, ?, ?)");
    insert.bind(1, player);
    insert.bind(2, npc);
    insert.bind(3, id);
    insert.bind(4, user);
    insert.bind(5, assistant);
    insert.write();

    CachedStatement prune(database,
        "DELETE FROM quest_memory WHERE seq IN ("
        "SELECT seq FROM quest_memory WHERE player = ? AND npc = ? ORDER BY seq DESC LIMIT -1 OFFSET ?"
        ")");
    prune.bind(1, player);
    prune.bind(2, npc);
    prune.bind(3, memory_limit);
    prune.write();
}

Json SinglePlayerService::recent_dialogue(DbConnection& database, std::int64_t player, const std::string& key) {
    CachedStatement query(database,
        "SELECT user, assistant FROM ("
        "SELECT seq, user, assistant FROM quest_memory WHERE player = ? AND npc = ? ORDER BY seq DESC LIMIT ?"
        ") ORDER BY seq");
    query.bind(1, player);
    query.bind(2, key);
    query.bind(3, memory_limit);

    Json turns = Json::array();
    while (query.row()) turns.push_back({{"user", query.text(0)}, {"assistant", query.text(1)}});
    return turns;
}

Json SinglePlayerService::guest(RequestControl* control) {
    const auto token = make_token();
    DbTransaction transaction(db_);
    if (!admit(control)) return error("request_timeout");

    CachedStatement insert(db_, "INSERT INTO quest_players(session_token) VALUES (?)");
    insert.bind(1, token);
    insert.write();
    const auto player = db_.last_insert_rowid();
    transaction.commit();
    return {{"ok", true}, {"player_id", player}, {"token", token}, {"stage", stages.at(untrained)}};
}

std::optional<std::int64_t> SinglePlayerService::resume(const std::string& token) {
    return resume_on(db_, token);
}

Json SinglePlayerService::state(std::int64_t player) {
    return state_on(db_, player);
}

Json SinglePlayerService::memory(std::int64_t player, const std::string& npc) {
    if (!config_.is_valid_npc(npc)) return Json::array();
    return recent_dialogue(db_, player, npc);
}

bool SinglePlayerService::record_probe(const std::string& id, const std::string& reply, RequestControl* control) {
    DbTransaction transaction(db_);
    if (!admit(control)) return false;

    CachedStatement insert(db_,
        "INSERT INTO smoke_requests(id, agent_reply) VALUES (?, ?) ON CONFLICT(id) DO NOTHING");
    insert.bind(1, id);
    insert.bind(2, reply);
    insert.write();
    transaction.commit();
    return true;
}

bool SinglePlayerService::valid_chat(const Json& input) const {
    const auto message = string_field(input, "message");
    return config_.is_valid_npc(string_field(input, "npc")) && !message.empty() &&
           message.size() <= 512 && message.find('\0') == std::string::npos;
}

void SinglePlayerService::save_chat(std::int64_t player, const std::string& id,
                                    const Json& input, const Json& response) {
    idempotency_.record(db_, player, id, "chat", input, response);
    save_dialogue(db_, player, id, string_field(input, "npc"),
                  string_field(input, "message"), string_field(response, "reply"));
}

bool SinglePlayerService::is_meditating(std::int64_t player, std::uint64_t connection) const {
    const auto online = online_training_.find(player);
    return online != online_training_.end() && online->second.connection == connection &&
           online->second.meditating && Clock::now() - online->second.updated <= training_lease;
}

Json SinglePlayerService::refresh_replayed_growth(Json response, std::int64_t id, std::uint64_t connection) {
    if (response.contains("growth")) {
        // A retry acknowledges the recorded action and reports the current player state.
        const auto player = load_player(db_, id);
        if (!player) return error("invalid_session");
        response["display_name"] = player->display_name;
        response["growth"] = load_growth(db_, id, *player).snapshot(is_meditating(id, connection));
    }
    return response;
}

Json SinglePlayerService::dialogue_context(std::int64_t id, const std::string& npc) {
    if (!config_.is_valid_npc(npc)) return error("invalid_request");
    const auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    Json result{{"state", state_reply(*player, false)}, {"history", memory(id, npc)}};
    const auto* region_npc = config_.find_journey_npc(npc);
    if (region_npc == nullptr) return result;
    if (load_growth(db_, id, *player).scene != region_npc->scene)
        return error("npc_unavailable");
    if (!region_npc->witnessed_event.empty() && has_journey_event(db_, id, region_npc->witnessed_event))
        result["evidence"] = region_npc->evidence;
    return result;
}

Json SinglePlayerService::perform(std::int64_t id, std::uint64_t connection, const std::string& request,
                                  const std::string& op, const Json& input, RequestControl* control) {
    if (!input.is_object() || (op == "learn" && !input.empty()) ||
        (op == "practice" && (input.size() != 1 || !input.contains("moves"))) ||
        (op == "verify" && (input.size() != 1 || !input.contains("permit")))) {
        return error("invalid_request");
    }
    if (op == "practice") {
        const auto& moves = input["moves"];
        if (!moves.is_array() || moves.size() != 3) return error("invalid_moves");
        for (const auto& move : moves) {
            if (!move.is_string() || move.get_ref<const std::string&>().size() > 7) {
                return error("invalid_moves");
            }
        }
    }
    if (op == "verify") {
        const auto permit = string_field(input, "permit");
        if (permit.size() != 32 || permit.find_first_not_of("0123456789abcdef") != std::string::npos) {
            return error("invalid_permit");
        }
    }

    DbTransaction transaction(db_);
    if (auto prior = idempotency_.lookup(db_, id, request, op, input)) {
        return refresh_replayed_growth(std::move(*prior), id, connection);
    }

    auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    if (!admit(control)) return error("request_timeout");

    Json response;
    if (op == "practice") {
        auto growth = load_growth(db_, id, *player);
        response = growth.scene == "courtyard" ? apply_action(db_, id, *player, op, input)
                                               : error("courtyard_required");
        if (response.value("ok", false)) {
            growth.outer = std::min(outer_cap, growth.outer + 10);
            save_growth(db_, id, growth);
            response["growth"] = growth.snapshot(is_meditating(id, connection));
        }
    } else {
        response = apply_action(db_, id, *player, op, input);
    }
    idempotency_.record(db_, id, request, op, input, response);
    transaction.commit();
    return response;
}

Json SinglePlayerService::cultivate(std::int64_t id, std::uint64_t connection, const std::string& request,
                                    const std::string& op, const Json& input, RequestControl* control) {
    const bool has_arg = op == "meditate" || op == "travel" || op == "set_name" || op == "journey";
    if (input.size() != static_cast<std::size_t>(has_arg) ||
        (op == "meditate" && (!input.contains("enabled") || !input["enabled"].is_boolean()))) {
        return error("invalid_request");
    }
    const auto destination = op == "travel" ? string_field(input, "destination") : std::string{};
    if (op == "travel" && destination != "courtyard" && destination != "trail" &&
        destination != "tomb" && destination != "tomb_room" && destination != "market" &&
        !is_remote_scene(destination)) {
        return error("unknown_destination");
    }

    DbTransaction transaction(db_);
    if (op != "growth") {
        if (auto prior = idempotency_.lookup(db_, id, request, op, input)) {
            return refresh_replayed_growth(std::move(*prior), id, connection);
        }
    }
    auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    if (!admit(control)) return error("request_timeout");
    auto growth = load_growth(db_, id, *player);

    const auto now = Clock::now();
    if (now >= next_training_cleanup_) {
        for (auto it = online_training_.begin(); it != online_training_.end();) {
            if (now - it->second.updated > training_lease) it = online_training_.erase(it);
            else ++it;
        }
        next_training_cleanup_ = now + training_lease;
    }
    const auto old = online_training_.find(id);
    const bool active = old != online_training_.end() && now - old->second.updated <= training_lease;
    const bool superseded = active && old->second.connection > connection;
    if (superseded && op != "growth") return error("training_in_other_window");
    const bool continuous = active && old->second.connection == connection;
    bool sitting = continuous && old->second.meditating;
    const int previous_inner = growth.inner_milli;
    if (continuous) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - old->second.updated);
        growth.inner_milli = std::min(inner_cap, previous_inner + static_cast<int>(elapsed.count()) *
                                                   (sitting ? (growth.scene == "tomb_room" ? 5 : 3) : 1));
    }

    Json response;
    if (op == "set_name") {
        const auto name = string_field(input, "name");
        if (!valid_name(name)) response = error("invalid_name");
        else {
            CachedStatement rename(db_, "UPDATE quest_players SET display_name = ? WHERE id = ?");
            rename.bind(1, name);
            rename.bind(2, id);
            rename.write();
            player->display_name = name;
        }
    } else if (op == "journey") {
        response = journey_action(db_, id, growth, string_field(input, "event"));
    } else if (op == "meditate") {
        const bool enabled = input["enabled"].get<bool>();
        if (enabled && growth.scene != "courtyard" && growth.scene != "tomb_room") response = error("courtyard_required");
        else sitting = enabled;
    } else if (op == "pickup_sword") {
        if (growth.scene != "courtyard") response = error("courtyard_required");
        else growth.has_sword = true;
    } else if (op == "equip_sword" || op == "unequip_sword") {
        if (!growth.has_sword) response = error("weapon_missing");
        else growth.sword_equipped = op == "equip_sword";
    } else if (op == "study_manual") {
        if (growth.scene != "tomb_room") response = error("tomb_required");
        else if (!growth.knows_jade) {
            growth.knows_jade = true;
            growth.outer = std::min(outer_cap, growth.outer + 5);
        }
    } else if (op == "elixir") {
        if (growth.elixirs == 0) response = error("no_elixir");
        else if (growth.inner_milli == inner_cap) response = error("inner_full");
        else {
            --growth.elixirs;
            growth.inner_milli = std::min(inner_cap, growth.inner_milli + elixir_bonus);
        }
    } else if (op == "travel") {
        if (!is_adjacent_scene(growth.scene, destination)) {
            response = error("use_mountain_trail");
        } else {
            growth.scene = destination;
            sitting = false;
        }
    }
    if (response.is_null() || response.value("ok", false)) {
        if (response.is_null()) response = Json::object();
        response.update(state_reply(*player, true));
        response["growth"] = growth.snapshot(sitting);
    }
    if (growth.inner_milli != previous_inner || (response.value("ok", false) && op != "growth")) {
        save_growth(db_, id, growth);
    }
    if (op != "growth") idempotency_.record(db_, id, request, op, input, response);
    transaction.commit();
    if (!superseded) online_training_.insert_or_assign(id, OnlineTraining{connection, now, sitting});
    return response;
}

Json SinglePlayerService::chat_tool(std::int64_t id, const std::string& request, const Json& input,
                                    const std::string& tool, RequestControl* control) {
    if (!valid_chat(input)) return error("invalid_request");

    DbTransaction transaction(db_);
    if (const auto prior = idempotency_.lookup(db_, id, request, "chat", input)) return *prior;

    auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    if (!admit(control)) return error("request_timeout");

    Json tool_result;
    const auto growth = load_growth(db_, id, *player);
    std::string reply;
    bool provide_permit = false;
    if (tool == "get_training_status") {
        tool_result = state_reply(*player, false);
        reply = "这是你当前的试练进度。";
    } else if (tool != "request_trial_token") {
        tool_result = error("invalid_tool");
        reply = "这件事我办不了。";
    } else if (string_field(input, "npc") != "instructor") {
        tool_result = error("tool_forbidden");
        reply = "试帖由练武坪的教习发放。";
    } else if (player->stage < qualified) {
        tool_result = error("trial_not_qualified");
        reply = "练武坪试练合格后才可请取试帖。";
    } else {
        if (player->stage == qualified) issue_permit(db_, id, *player);
        tool_result = state_reply(*player, false);
        reply = training_reply(*player);
        provide_permit = true;
    }

    tool_result["stage"] = stages.at(player->stage);
    const auto guidance = training_guidance(*player, growth);
    tool_result["guidance"] = guidance;
    reply += guidance;
    auto response = state_reply(*player, provide_permit);
    response["reply"] = reply;
    response["degraded"] = false;
    response["tool_result"] = std::move(tool_result);
    save_chat(id, request, input, response);
    transaction.commit();
    return response;
}

Json SinglePlayerService::finish_chat(std::int64_t id, const std::string& request, const Json& input,
                                      const Json& response, RequestControl* control) {
    if (!valid_chat(input)) return error("invalid_request");
    const auto reply = string_field(response, "reply");
    if (reply.empty() || reply.size() > 1024 || reply.find('\0') != std::string::npos) {
        return error("invalid_agent_reply");
    }
    const auto degraded = response.find("degraded");
    if (degraded == response.end() || !degraded->is_boolean()) return error("invalid_agent_reply");

    DbTransaction transaction(db_);
    if (const auto prior = idempotency_.lookup(db_, id, request, "chat", input)) return *prior;

    const auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    if (!admit(control)) return error("request_timeout");

    auto result = state_reply(*player, false);
    result["reply"] = reply;
    result["degraded"] = *degraded;
    save_chat(id, request, input, result);
    transaction.commit();
    return result;
}

}  // namespace zhongnan
