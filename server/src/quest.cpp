#include "quest.hpp"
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
#include <vector>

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

Json error(const char* code) {
    return {{"ok", false}, {"error", code}};
}

bool admit(RequestControl* control) {
    return control == nullptr || control->begin_commit();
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

struct Growth {
    int inner_milli;
    int outer;
    int elixirs;
    std::string scene;

    bool has_sword = false;
    bool sword_equipped = false;
    bool knows_jade = false;
    bool knows_huashan = false;
    std::vector<std::string> events;

    Json snapshot(const Player&, bool meditating) const {
        const int inner = inner_milli / milli_per_point;
        return {{"inner", inner}, {"outer", outer}, {"power", inner + outer}, {"elixirs", elixirs},
                {"meditating", meditating}, {"can_travel", true}, {"has_sword", has_sword}, {"sword_equipped", sword_equipped}, {"knows_jade", knows_jade},
                {"knows_huashan", knows_huashan}, {"scene", scene}, {"events", events},
                {"inner_required", inner_required}, {"outer_required", outer_required}};
    }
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
        Growth growth{0, player.stage >= qualified ? 10 : 0, 1, "courtyard", false, false, false, false, std::move(events)};
        return growth;
    }
    return {static_cast<int>(query.integer(0)), static_cast<int>(query.integer(1)),
            static_cast<int>(query.integer(2)), query.text(3), query.integer(4) != 0, query.integer(5) != 0, query.integer(6) != 0, query.integer(7) != 0,
            std::move(events)};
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

std::string string_field(const Json& object, const char* key) {
    const auto field = object.find(key);
    if (field == object.end() || !field->is_string()) return {};
    return field->get<std::string>();
}

struct JourneyNpc {
    std::string_view id;
    std::string_view scene;
    std::string_view witnessed_event;
    const char* evidence;
};

constexpr std::array<JourneyNpc, 11> journey_npcs{{
    {"hong", "huashan", "watch_duel", "你方才在雪脊旁看了半天，倒耐得住风雪。"},
    {"ouyang", "huashan", "show_form", "孩儿，你刚才代演那一式，已摸着运劲的门道。"},
    {"valley_guest", "jueqing_valley", "help_traveler", "多亏你扶我离开情花径。"},
    {"gongsun", "jueqing_valley", "help_traveler", "那位旅人告诉我，是杨过救了他。多谢你出手。"},
    {"guzhu", "jueqing_valley", "valley_gate", "方才你走到内院门口。若有事，请先在庄门说清。"},
    {"guo", "xiangyang", "take_medicine", "过儿，我把药箱交给你了。去找蓉儿吧。"},
    {"huang", "xiangyang", "deliver_medicine", "过儿，你送来的药箱已交给医棚。"},
    {"boatman", "peach_island", "read_landmark", "我方才说的潮声与刻石，便是辨认回程的线索。"},
    {"yaoshi", "peach_island", "explain_path", "你刚才说的辨路之法有点意思。"},
    {"porter", "market", "take_errand", "少侠，我方才托你找的货单是交给前面那位行商的。"},
    {"merchant", "market", "report_errand", "你已经帮我找回了那张货单，多谢。"}
}};

auto find_journey_npc(std::string_view id) {
    return std::find_if(journey_npcs.begin(), journey_npcs.end(), [&](const JourneyNpc& npc) {
        return npc.id == id;
    });
}

bool valid_npc(const std::string& npc) {
    return npc == "instructor" || npc == "keeper" || find_journey_npc(npc) != journey_npcs.end();
}

bool valid_chat(const Json& input) {
    const auto message = string_field(input, "message");
    return valid_npc(string_field(input, "npc")) && !message.empty() && message.size() <= 512 &&
           message.find('\0') == std::string::npos;
}

void save_request(DbConnection& database, std::int64_t player, const std::string& id,
                  const std::string& op, const Json& input, const Json& response) {
    CachedStatement insert(database,
        "INSERT INTO quest_requests(player, request_id, operation, input, response) "
        "VALUES (?, ?, ?, ?, ?)");
    insert.bind(1, player);
    insert.bind(2, id);
    insert.bind(3, op);
    insert.bind(4, input.dump());
    insert.bind(5, response.dump());
    insert.write();
}

std::string life_memory_key(std::int64_t life, const std::string& npc) {
    return "life:" + std::to_string(life) + ":" + npc;
}

void save_dialogue(DbConnection& database, std::int64_t player, const std::string& id,
                   const std::string& npc, const std::string& user, const std::string& assistant) {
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

void save_chat(DbConnection& database, std::int64_t player, const std::string& id,
               const Json& input, const Json& response) {
    save_request(database, player, id, "chat", input, response);
    save_dialogue(database, player, id, string_field(input, "npc"),
                  string_field(input, "message"), string_field(response, "reply"));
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

constexpr std::array<std::string_view, 4> remote_places{
    "huashan", "jueqing_valley", "xiangyang", "peach_island"
};

bool is_remote(std::string_view scene) {
    return std::find(remote_places.begin(), remote_places.end(), scene) != remote_places.end();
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

bool has_journey_event(DbConnection& database, std::int64_t player, std::string_view event, std::int64_t life = 0) {
    CachedStatement check(database, life ? "SELECT 1 FROM life_journey WHERE player=? AND event=? AND life=?" :
                                           "SELECT 1 FROM quest_journey WHERE player=? AND event=?");
    check.bind(1, player);
    check.bind(2, std::string(event));
    if (life) check.bind(3, life);
    return check.row();
}

bool record_journey_event(DbConnection& database, std::int64_t player, const std::string& event, std::int64_t life = 0) {
    CachedStatement insert(database, life ? "INSERT OR IGNORE INTO life_journey(player,event,life) VALUES (?,?,?)" :
                                            "INSERT OR IGNORE INTO quest_journey(player,event) VALUES (?,?)");
    insert.bind(1, player);
    insert.bind(2, event);
    if (life) insert.bind(3, life);
    insert.write();
    return database.changes() != 0;
}

Json record_milestone(DbConnection& database, std::int64_t player, Growth& growth,
                      const std::string& event, int outer_bonus,
                      const char* already_msg, const char* reward_msg) {
    if (!record_journey_event(database, player, event))
        return {{"ok", true}, {"event_reply", already_msg}};
    growth.events.push_back(event);
    growth.outer = std::min(outer_cap, growth.outer + outer_bonus);
    return {{"ok", true}, {"event_reply", reward_msg}};
}

Json journey_action(DbConnection& database, std::int64_t player, Growth& growth, const std::string& event, std::int64_t life = 0) {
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
        return {{"ok", true}, {"event_reply",message}, {"completed",true}};
    }
    return {{"ok", true}, {"event_reply",message}};
}

bool adjacent(const std::string& from, const std::string& to) {
    if (is_remote(from) || is_remote(to))
        return from == to || (from == "market" && is_remote(to)) || (to == "market" && is_remote(from));
    if (from == "tomb_room" || to == "tomb_room")
        return from == to || from == "tomb" || to == "tomb";
    return from == to || from == "trail" || to == "trail";
}

constexpr std::array<std::string_view, 4> home_yards{
    "home_yard_1", "home_yard_2", "home_yard_3", "home_yard_4"};
constexpr std::array<std::string_view, 4> home_rooms{
    "home_room_1", "home_room_2", "home_room_3", "home_room_4"};

bool dwelling(std::string_view scene) {
    return scene == "village_lane" ||
           std::find(home_yards.begin(), home_yards.end(), scene) != home_yards.end() ||
           std::find(home_rooms.begin(), home_rooms.end(), scene) != home_rooms.end();
}

struct TrailLink {
    std::string_view from, to;
    int exit, entrance;
};

constexpr TrailLink expansion_links[]{
    {"jueqing_valley","heartbreak_cliff",6,0}, {"heartbreak_cliff","cliff_pool",5,0},
    {"cliff_pool","hidden_vale",4,0}, {"xiangyang","eagle_forest",6,0},
    {"eagle_forest","sword_tomb",6,0}, {"eagle_forest","eagle_stream",4,0},
    {"xiangyang","city_wall",5,0}
};

std::optional<int> expansion_exit(std::string_view scene, std::string_view target) {
    for (const auto& link : expansion_links) {
        if (scene==link.from && target==link.to) return link.exit;
        if (scene==link.to && target==link.from) return link.entrance;
    }
    return std::nullopt;
}

bool expansion_scene(std::string_view scene) {
    return std::any_of(std::begin(expansion_links),std::end(expansion_links),
        [&](const auto& link) { return scene==link.to; });
}

struct Siege {
    std::int64_t started = -1;
    int aid = 0, supply = 0, guard = 0;
    std::string phase(std::int64_t time) const {
        if (started<0) return "peace";
        if (guard>=2 && aid+supply>=2) return "held";
        return time-started>=120000 ? "retreat" : "attack";
    }
};

Siege load_siege(DbConnection& db) {
    CachedStatement read(db, "SELECT started,aid,supply,guard FROM life_siege WHERE id=1");
    read.row();
    return {read.integer(0), static_cast<int>(read.integer(1)), static_cast<int>(read.integer(2)), static_cast<int>(read.integer(3))};
}

Json scene_residents(std::string_view scene, std::int64_t elapsed, int tomb_visitors, bool attack) {
    Json residents = Json::array();
    const auto add = [&](const char* id, std::string_view place, int tile, const char* work) {
        if (scene==place) residents.push_back({{"id",id},{"tile",tile},{"activity",work}});
    };
    const auto time = elapsed%360000;
    if (time>=240000) add("keeper","hidden_vale",4,"tend");
    else if (time>=180000 || tomb_visitors>=3) add("keeper","tomb",5,"listen");
    else add("keeper","tomb_room",3,"practice");
    add("eagle",time%120000<45000 ? "eagle_forest" : "eagle_stream",3,"scout");
    add("gongsun","jueqing_valley",time%120000<90000 ? 4 : 2,"tend");
    add("guo",attack ? "city_wall" : "xiangyang",attack ? 3 : 2,attack ? "defend" : "practice");
    add("huang",attack ? "city_wall" : "xiangyang",4,attack ? "direct" : "tend");
    add("yelv","city_wall",2,attack ? "defend" : "scout");
    return residents;
}

Json life_weapon_action(DbConnection& db, std::int64_t player, std::int64_t life,
                        const std::string& scene, std::int64_t tile, const std::string& verb) {
    const auto separator = verb.find(':', 7);
    if (separator == std::string::npos) return error("invalid_request");
    const auto action = verb.substr(7, separator - 7);
    const auto weapon = verb.substr(separator + 1);
    std::string name;
    std::string item_scene;
    std::int64_t item_tile = 0;
    std::int64_t item_owner = 0;
    std::int64_t item_life = 0;
    {
        CachedStatement item(db, "SELECT name,scene,tile,owner,life FROM life_weapons WHERE id=?");
        item.bind(1, weapon);
        if (!item.row()) return error("weapon_missing");
        name = item.text(0);
        item_scene = item.text(1);
        item_tile = item.integer(2);
        item_owner = item.integer(3);
        item_life = item.integer(4);
    }
    if (action == "take") {
        if (item_owner != 0 || item_scene != scene || item_tile != tile) return error("weapon_unavailable");
        CachedStatement take(db, "UPDATE life_weapons SET owner=?,life=? WHERE id=?");
        take.bind(1, player); take.bind(2, life); take.bind(3, weapon); take.write();
        return {{"ok", true}, {"message", "你拾起了" + name + "。"}};
    }
    if (item_owner != player || item_life != life) return error("weapon_unavailable");
    if (action == "drop") {
        CachedStatement drop(db, "UPDATE life_weapons SET owner=NULL,life=0,equipped=0,scene=?,tile=? WHERE id=?");
        drop.bind(1, scene); drop.bind(2, tile); drop.bind(3, weapon); drop.write();
        return {{"ok", true}, {"message", "你放下了" + name + "。"}};
    }
    if (action != "use") return error("invalid_request");
    CachedStatement equip(db, "UPDATE life_weapons SET equipped=(id=?) WHERE owner=? AND life=?");
    equip.bind(1, weapon); equip.bind(2, player); equip.bind(3, life); equip.write();
    const bool mastered = has_journey_event(db, player, "heavy_form", life);
    const auto motion = weapon == "heavy" ? (mastered ? "你运劲收住了沉重的剑身。" : "剑势沉重，收势时险些失去平衡。") : "你试了试兵器的分量。";
    return {{"ok", true}, {"message", "你握住" + name + "。" + motion}};
}

bool life_adjacent(const std::string& from, const std::string& to) {
    if (expansion_scene(from) || expansion_scene(to)) return expansion_exit(from,to).has_value();
    if (!dwelling(from) && !dwelling(to)) return adjacent(from,to);
    if (from == to) return true;
    const auto connects = [&](std::string_view first,std::string_view second) {
        return (first==from && second==to) || (second==from && first==to);
    };
    if (connects("market","village_lane")) return true;
    for (std::size_t index=0;index<home_yards.size();++index) {
        if (connects("village_lane",home_yards[index]) || connects(home_yards[index],home_rooms[index]))
            return true;
    }
    return false;
}

std::string wall_guard_weapon(DbConnection& db, std::int64_t elapsed, const Siege& siege) {
    if (siege.phase(elapsed) != "attack") return {};
    CachedStatement spear(db, "SELECT 1 FROM life_weapons WHERE id='wall_spear' AND owner IS NULL AND scene='city_wall' AND tile=2");
    return spear.row() ? "wall_spear" : "";
}

}  // namespace

Quest::Quest(const char* path, std::optional<std::uint32_t> world_seed)
    : db_(path, DbConnection::Mode::read_write) {
    DbTransaction schema(db_);
    db_.execute(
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
    migrate_growth(db_);
    if (schema_version(db_) == 1) {
        db_.execute("ALTER TABLE quest_growth ADD COLUMN has_sword INTEGER NOT NULL DEFAULT 0;"
                    "ALTER TABLE quest_growth ADD COLUMN sword_equipped INTEGER NOT NULL DEFAULT 0;"
                    "ALTER TABLE quest_growth ADD COLUMN knows_jade INTEGER NOT NULL DEFAULT 0;"
                    "PRAGMA user_version = 2;");
    }
    if (schema_version(db_) == 2) {
        db_.execute("ALTER TABLE quest_growth ADD COLUMN in_chamber INTEGER NOT NULL DEFAULT 0;"
                    "PRAGMA user_version = 3;");
    }
    if (schema_version(db_) == 3) {
        db_.execute("ALTER TABLE quest_players ADD COLUMN display_name TEXT NOT NULL DEFAULT '';"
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
    db_.execute("CREATE TABLE IF NOT EXISTS life_world(id INTEGER PRIMARY KEY,elapsed INTEGER NOT NULL,ripe INTEGER NOT NULL);"
                "INSERT OR IGNORE INTO life_world VALUES(1,0,0);"
                "CREATE TABLE IF NOT EXISTS life_actor(player INTEGER PRIMARY KEY, life INTEGER DEFAULT 1,"
                "age_ms INTEGER DEFAULT 0, scene TEXT DEFAULT 'courtyard', herbs INTEGER DEFAULT 0,"
                "coins INTEGER DEFAULT 0,hp INTEGER DEFAULT 2,sword INTEGER DEFAULT 0,fragment INTEGER DEFAULT 0,"
                "family INTEGER DEFAULT 0,helped INTEGER DEFAULT 0);");
    db_.execute("CREATE TABLE IF NOT EXISTS life_position(player INTEGER PRIMARY KEY, tile INTEGER NOT NULL DEFAULT 2,"
                "revision INTEGER NOT NULL DEFAULT 0);");
    db_.execute("CREATE TABLE IF NOT EXISTS life_random(id INTEGER PRIMARY KEY, value INTEGER NOT NULL);"
                "CREATE TABLE IF NOT EXISTS life_spar(player INTEGER PRIMARY KEY, stance TEXT NOT NULL);");
    {
        CachedStatement seed(db_, "INSERT OR IGNORE INTO life_random VALUES(1,?)");
        std::uint32_t initial_seed = 0;
        if (world_seed) initial_seed = *world_seed;
        else sqlite3_randomness(sizeof(initial_seed), &initial_seed);
        seed.bind(1, initial_seed);
        seed.write();
    }
    db_.execute("CREATE TABLE IF NOT EXISTS life_journey(player INTEGER NOT NULL, event TEXT NOT NULL,"
                "life INTEGER NOT NULL, PRIMARY KEY(player,life,event));");
    db_.execute("CREATE TABLE IF NOT EXISTS life_appointments(player INTEGER NOT NULL,life INTEGER NOT NULL,"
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

Quest::~Quest() = default;

Json Quest::guest(RequestControl* control) {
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

std::optional<std::int64_t> Quest::resume_on(DbConnection& conn, const std::string& token) {
    if (token.size() != 32 || token.find_first_not_of("0123456789abcdef") != std::string::npos) {
        return std::nullopt;
    }
    CachedStatement query(conn, "SELECT id FROM quest_players WHERE session_token = ?");
    query.bind(1, token);
    if (!query.row()) return std::nullopt;
    return query.integer(0);
}

std::optional<std::int64_t> Quest::resume(const std::string& token) {
    return resume_on(db_, token);
}

Json Quest::state_on(DbConnection& conn, std::int64_t id) {
    const auto player = load_player(conn, id);
    if (!player) return error("invalid_session");
    return state_reply(*player, true);
}

Json Quest::state(std::int64_t id) {
    return state_on(db_, id);
}

Json Quest::life_guide_on(DbConnection& conn, std::int64_t player) {
    std::int64_t life = 0;
    std::int64_t sword = 0;
    {
        CachedStatement actor(conn, "SELECT life,sword FROM life_actor WHERE player=?");
        actor.bind(1, player);
        if (!actor.row()) return error("invalid_session");
        life = actor.integer(0);
        sword = actor.integer(1);
    }
    const auto completed = [&](std::string_view event) { return has_journey_event(conn, player, event, life); };
    int trials = 0;
    for (const auto* event : {"show_form", "ask_herbs", "deliver_medicine", "explain_path"})
        if (completed(event)) ++trials;
    const int chapter = sword == 0 ? 1 : !completed("jade_manual") ? 2 :
        !completed("report_errand") ? 3 : trials < 4 ? 4 : 5;
    return {{"ok", true}, {"life", life}, {"chapter", chapter}, {"trials", trials}};
}

Json Quest::life_guide(std::int64_t player) {
    return life_guide_on(db_, player);
}

Json Quest::memory(std::int64_t player, const std::string& npc) {
    if (!valid_npc(npc)) return Json::array();
    return recent_dialogue(player, npc);
}

Json Quest::recent_dialogue(std::int64_t player, const std::string& npc) {
    CachedStatement query(db_,
        "SELECT user, assistant FROM ("
        "SELECT seq, user, assistant FROM quest_memory WHERE player = ? AND npc = ? ORDER BY seq DESC LIMIT ?"
        ") ORDER BY seq");
    query.bind(1, player);
    query.bind(2, npc);
    query.bind(3, memory_limit);

    Json turns = Json::array();
    while (query.row()) turns.push_back({{"user", query.text(0)}, {"assistant", query.text(1)}});
    return turns;
}

Json Quest::life_dialogue_context(std::int64_t player, std::int64_t life, const std::string& npc) {
    Json result{{"history", recent_dialogue(player, life_memory_key(life, npc))}};
    const auto resident = find_journey_npc(npc);
    if (resident != journey_npcs.end() && !resident->witnessed_event.empty() &&
        has_journey_event(db_, player, std::string(resident->witnessed_event), life)) {
        result["event"] = resident->witnessed_event;
    }
    return result;
}

Json Quest::finish_life_chat(std::int64_t player, const std::string& id, const Json& input,
                            const std::string& npc, const Json& response, RequestControl* control) {
    DbTransaction transaction(db_);
    if (auto prior = replay(player, id, "life_chat", input)) return *prior;
    if (!admit(control)) return error("request_timeout");
    save_request(db_, player, id, "life_chat", input, response);
    if (!response.value("degraded", true)) {
        save_dialogue(db_, player, id, life_memory_key(input.at("life").get<std::int64_t>(), npc),
                      string_field(input, "message"), string_field(response, "message"));
    }
    transaction.commit();
    return response;
}

bool Quest::record_probe(const std::string& id, const std::string& reply, RequestControl* control) {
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

std::optional<Json> Quest::replay(std::int64_t player, const std::string& id, const std::string& op,
                                  const Json& input) {
    CachedStatement query(db_,
        "SELECT operation, input, response FROM quest_requests WHERE player = ? AND request_id = ?");
    query.bind(1, player);
    query.bind(2, id);
    if (!query.row()) return std::nullopt;
    if (query.text(0) != op || query.text(1) != input.dump()) return error("id_conflict");
    return Json::parse(query.text(2));
}

bool Quest::is_meditating(std::int64_t player, std::uint64_t connection) const {
    const auto online = online_training_.find(player);
    return online != online_training_.end() && online->second.connection == connection &&
           online->second.meditating && Clock::now() - online->second.updated <= training_lease;
}

Json Quest::refresh_replayed_growth(Json response, std::int64_t id, std::uint64_t connection) {
    if (response.contains("growth")) {
        // A retry acknowledges the recorded action and reports the current player state.
        const auto player = load_player(db_, id);
        if (!player) return error("invalid_session");
        response["display_name"] = player->display_name;
        response["growth"] = load_growth(db_, id, *player).snapshot(*player, is_meditating(id, connection));
    }
    return response;
}

Json Quest::dialogue_context(std::int64_t id, const std::string& npc) {
    if (!valid_npc(npc)) return error("invalid_request");
    const auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    Json result{{"state", state_reply(*player, false)}, {"history", memory(id, npc)}};
    const auto region_npc = find_journey_npc(npc);
    if (region_npc == journey_npcs.end()) return result;
    if (load_growth(db_, id, *player).scene != region_npc->scene)
        return error("npc_unavailable");
    if (!region_npc->witnessed_event.empty() && has_journey_event(db_, id, region_npc->witnessed_event))
        result["evidence"] = region_npc->evidence;
    return result;
}

Json Quest::perform(std::int64_t id, std::uint64_t connection, const std::string& request, const std::string& op,
                    const Json& input, RequestControl* control) {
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
    if (auto prior = replay(id, request, op, input)) {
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
            response["growth"] = growth.snapshot(*player, is_meditating(id, connection));
        }
    } else {
        response = apply_action(db_, id, *player, op, input);
    }
    save_request(db_, id, request, op, input, response);
    transaction.commit();
    return response;
}

Json Quest::cultivate(std::int64_t id, std::uint64_t connection, const std::string& request,
                      const std::string& op, const Json& input, RequestControl* control) {
    const bool has_arg = op == "meditate" || op == "travel" || op == "set_name" || op == "journey";
    if (input.size() != static_cast<std::size_t>(has_arg) ||
        (op == "meditate" && (!input.contains("enabled") || !input["enabled"].is_boolean()))) {
        return error("invalid_request");
    }
    const auto destination = op == "travel" ? string_field(input, "destination") : std::string{};
    if (op == "travel" && destination != "courtyard" && destination != "trail" &&
        destination != "tomb" && destination != "tomb_room" && destination != "market" && !is_remote(destination)) {
        return error("unknown_destination");
    }

    DbTransaction transaction(db_);
    if (op != "growth") {
        if (auto prior = replay(id, request, op, input)) {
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
        if (!adjacent(growth.scene, destination)) {
            response = error("use_mountain_trail");
        } else {
            growth.scene = destination;
            sitting = false;
        }
    }
    if (response.is_null() || response.value("ok", false)) {
        if (response.is_null()) response = Json::object();
        response.update(state_reply(*player, true));
        response["growth"] = growth.snapshot(*player, sitting);
    }
    if (growth.inner_milli != previous_inner || (response.value("ok", false) && op != "growth")) {
        save_growth(db_, id, growth);
    }
    if (op != "growth") save_request(db_, id, request, op, input, response);
    transaction.commit();
    if (!superseded) online_training_.insert_or_assign(id, OnlineTraining{connection, now, sitting});
    return response;
}

Json Quest::chat_tool(std::int64_t id, const std::string& request, const Json& input,
                      const std::string& tool, RequestControl* control) {
    if (!valid_chat(input)) return error("invalid_request");

    DbTransaction transaction(db_);
    if (const auto prior = replay(id, request, "chat", input)) return *prior;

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
    save_chat(db_, id, request, input, response);
    transaction.commit();
    return response;
}

Json Quest::finish_chat(std::int64_t id, const std::string& request, const Json& input,
                        const Json& response, RequestControl* control) {
    if (!valid_chat(input)) return error("invalid_request");
    const auto reply = string_field(response, "reply");
    if (reply.empty() || reply.size() > 1024 || reply.find('\0') != std::string::npos) {
        return error("invalid_agent_reply");
    }
    const auto degraded = response.find("degraded");
    if (degraded == response.end() || !degraded->is_boolean()) return error("invalid_agent_reply");

    DbTransaction transaction(db_);
    if (const auto prior = replay(id, request, "chat", input)) return *prior;

    const auto player = load_player(db_, id);
    if (!player) return error("invalid_session");
    if (!admit(control)) return error("request_timeout");

    auto result = state_reply(*player, false);
    result["reply"] = reply;
    result["degraded"] = *degraded;
    save_chat(db_, id, request, input, result);
    transaction.commit();
    return result;
}

Json Quest::build_life_snapshot(std::int64_t id, const LifeSnapshot& snap, std::string& equipped_weapon) {
    constexpr std::int64_t visible_radius = 2;
    constexpr std::size_t snapshot_limit = 12;
    Json peers = Json::array();
    std::vector<std::pair<std::int64_t, std::int64_t>> nearby;
    for (const auto& [peer, presence] : life_presence_) {
        if (peer == id || presence.scene != snap.scene || (presence.closed && presence.closed->load())) continue;
        const auto distance = std::abs(presence.tile - snap.tile);
        if (distance <= visible_radius) nearby.emplace_back(distance, peer);
    }
    const auto count = std::min(snapshot_limit, nearby.size());
    std::partial_sort(nearby.begin(), nearby.begin() + static_cast<std::ptrdiff_t>(count), nearby.end());
    for (std::size_t i = 0; i < count; ++i) {
        const auto peer = nearby[i].second;
        const auto& presence = life_presence_.at(peer);
        peers.push_back({{"id", peer}, {"name", presence.name}, {"tile", presence.tile}, {"weapon", presence.weapon}});
    }
    Json result = {{"ok", true}, {"life", snap.generation}, {"age", (snap.generation == 1 ? 15 : 7) + snap.lived / 60000},
                   {"year", snap.elapsed / 60000}, {"scene", snap.scene}, {"herbs", snap.herbs}, {"coins", snap.coins},
                   {"hp", snap.hp}, {"sword", snap.sword}, {"family", snap.family}, {"ripe", snap.elapsed >= snap.ripe},
                   {"memory", snap.memory}, {"stance", snap.stance}, {"won", snap.won}, {"peers", peers},
                   {"message", snap.message}, {"helped", snap.helped}, {"tile", snap.tile}, {"revision", snap.revision}};
    std::string guard_weapon;
    if (snap.scene == "courtyard") result["jade_step"] = has_journey_event(db_, id, "jade_manual", snap.generation);
    if (expansion_scene(snap.scene) || snap.scene == "tomb" || snap.scene == "tomb_room" ||
        snap.scene == "jueqing_valley" || snap.scene == "xiangyang") {
        const auto siege = (snap.scene == "city_wall" || snap.scene == "xiangyang") ? load_siege(db_) : Siege{};
        const auto phase = siege.phase(snap.elapsed);
        const auto visitors = (snap.scene == "tomb" || snap.scene == "tomb_room") ? std::count_if(
            life_presence_.begin(), life_presence_.end(),
            [&](const auto& entry) {
                const auto& presence = entry.second;
                return entry.first != id && presence.scene == "tomb_room" && (!presence.closed || !presence.closed->load());
            }) : 0;
        result["residents"] = scene_residents(snap.scene, snap.elapsed,
            static_cast<int>(visitors) + (snap.scene == "tomb_room" ? 1 : 0), phase == "attack");
        if (snap.scene == "city_wall") {
            guard_weapon = wall_guard_weapon(db_, snap.elapsed, siege);
            for (auto& resident : result["residents"])
                if (resident.at("id") == "yelv") resident["weapon"] = guard_weapon;
        }
        if (snap.scene == "hidden_vale") result["vale_clue"] = "水洞后的玉蜂绕着石屋飞舞。";
        if (snap.scene == "city_wall" || snap.scene == "xiangyang")
            result["siege"] = {{"phase", phase},
                               {"seconds", phase == "attack" ? (siege.started + 120000 - snap.elapsed + 999) / 1000 : 0},
                               {"aid", siege.aid}, {"supply", siege.supply}, {"guard", siege.guard}};
    }
    result["weapons"] = Json::array();
    equipped_weapon.clear();
    {
        CachedStatement weapons(db_, "SELECT id,name,owner,equipped FROM life_weapons "
                                     "WHERE (owner IS NULL AND scene=? AND tile=?) OR (owner=? AND life=?) ORDER BY id");
        weapons.bind(1, snap.scene);
        weapons.bind(2, snap.tile);
        weapons.bind(3, id);
        weapons.bind(4, snap.generation);
        while (weapons.row()) {
            const auto weapon_id = weapons.text(0);
            if (weapon_id == guard_weapon) continue;
            if (weapons.integer(3) != 0) equipped_weapon = weapon_id;
            result["weapons"].push_back({{"id", weapon_id}, {"name", weapons.text(1)},
                                         {"carried", weapons.integer(2) != 0}, {"equipped", weapons.integer(3) != 0}});
        }
    }
    if (snap.is_look && snap.scene == "market") result["sold_herbs"] = has_journey_event(db_, id, "herbs_sold", snap.generation);
    if (snap.scene == "tomb") {
        result["rescue"] = snap.rescue;
        result["rescue_seconds"] = std::max<std::int64_t>(0, (snap.deadline - snap.elapsed + 999) / 1000);
        if (snap.rescue == "saved") result["sun_greeting"] = snap.rescue_memory;
    }
    if (snap.scene == "tomb" || snap.scene == "market") {
        result["sun_knowledge"] = has_journey_event(db_, id, "sun_witness", snap.generation) ? "outcome" :
            has_journey_event(db_, id, "sun_injury", snap.generation) ? "injury" : "none";
    }
    if (snap.scene == "market" && !snap.reporter.empty())
        result["sun_report"] = "据" + snap.reporter + "所说，孙婆婆" + (snap.rescue == "saved" ? "获救了。" : "已经离世。");
    if (snap.scene == "market" || snap.scene == "courtyard") {
        const std::string topic = snap.scene == "market" ? "buyer" : "mentor";
        std::optional<std::int64_t> due;
        {
            CachedStatement query(db_, "SELECT due FROM life_appointments WHERE player=? AND life=? AND event=?");
            query.bind(1, id);
            query.bind(2, snap.generation);
            query.bind(3, topic);
            if (query.row()) due = query.integer(0);
        }
        if (due && !has_journey_event(db_, id, topic + "_completed", snap.generation))
            result["appointment"] = std::max<std::int64_t>(0, (*due - snap.elapsed + 999) / 1000);
    }
    {
        CachedStatement journal(db_, "SELECT a.event,a.due FROM life_appointments a WHERE a.player=? AND a.life=? "
                                     "AND a.event IN ('mentor','buyer') AND NOT EXISTS "
                                     "(SELECT 1 FROM life_journey j WHERE j.player=a.player AND j.life=a.life "
                                     "AND j.event=a.event||'_completed') ORDER BY a.due,a.event LIMIT 1");
        journal.bind(1, id);
        journal.bind(2, snap.generation);
        if (journal.row()) {
            const auto remaining = std::max<std::int64_t>(0, (journal.integer(1) - snap.elapsed + 999) / 1000);
            result["journal"] = {{"event", journal.text(0)}, {"seconds", remaining}};
        }
    }
    return result;
}

Json Quest::life(std::int64_t id, std::uint64_t connection, const std::string& request,
                 const Json& input, RequestControl* control, std::shared_ptr<std::atomic<std::int64_t>> closed) {
    const auto started = Clock::now();
    const auto verb = string_field(input, "verb");
    if (input.size() != 2 || !input.contains("life") || !input["life"].is_number_integer())
        return error("invalid_request");

    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();

    // Zero-write fast path for steady-state look snapshots when no peer has departed.
    if (verb == "look") {
        if (control && control->expired()) return error("request_timeout");
        std::int64_t active_until = world_seen_;
        bool has_departed = false;
        for (const auto& [player, presence] : life_presence_) {
            const auto ended = presence.closed ? presence.closed->load() : 0;
            if (ended) {
                has_departed = true;
                break;
            }
            active_until = std::max(active_until, now);
        }
        if (!has_departed) {
            const auto old = life_presence_.find(id);
            if (old != life_presence_.end() && old->second.connection > connection)
                return error("session_superseded");

            bool initialized = false;
            LifeSnapshot snap;
            snap.is_look = true;
            std::string raw_name;
            {
                CachedStatement query(db_,
                    "SELECT a.life,a.age_ms,a.scene,a.herbs,a.coins,a.hp,a.sword,a.fragment,a.family,a.helped,"
                    "w.elapsed,w.ripe,p.display_name,pos.tile,pos.revision "
                    "FROM life_actor a JOIN quest_players p ON p.id=a.player "
                    "JOIN life_position pos ON pos.player=a.player "
                    "CROSS JOIN life_world w WHERE a.player=? AND w.id=1");
                query.bind(1, id);
                if (query.row()) {
                    initialized = true;
                    snap.generation = query.integer(0);
                    snap.lived = query.integer(1);
                    snap.scene = query.text(2);
                    snap.herbs = query.integer(3);
                    snap.coins = query.integer(4);
                    snap.hp = query.integer(5);
                    snap.sword = query.integer(6);
                    snap.family = query.integer(8);
                    snap.helped = query.integer(9);
                    snap.elapsed = query.integer(10);
                    snap.ripe = query.integer(11);
                    raw_name = query.text(12);
                    snap.tile = query.integer(13);
                    snap.revision = query.integer(14);
                }
            }
            if (initialized) {
                snap.elapsed += std::max<std::int64_t>(0, active_until - world_seen_);
                if (old != life_presence_.end()) {
                    snap.lived += std::max<std::int64_t>(0, now - old->second.seen);
                }
                {
                    CachedStatement bout(db_, "SELECT stance FROM life_spar WHERE player=?");
                    bout.bind(1, id);
                    if (bout.row()) snap.stance = bout.text(0);
                }
                if (snap.scene == "tomb" || snap.scene == "market") {
                    std::int64_t rescuer = 0;
                    std::int64_t rescuer_life = 0;
                    std::string rescuer_name;
                    {
                        CachedStatement event(db_, "SELECT outcome,deadline,rescuer,rescuer_life,rescuer_name,reporter FROM sun_event WHERE id=1");
                        event.row();
                        snap.rescue = event.text(0);
                        snap.deadline = event.integer(1);
                        rescuer = event.integer(2);
                        rescuer_life = event.integer(3);
                        rescuer_name = event.text(4);
                        snap.reporter = event.text(5);
                    }
                    if (snap.rescue == "wounded" && snap.elapsed >= snap.deadline) {
                        snap.rescue = "lost";
                    }
                    if (snap.rescue == "saved") {
                        snap.rescue_memory = rescuer == id && rescuer_life == snap.generation ?
                            "当年蒙你送药，老身记得这份情。" : "老身曾蒙" + rescuer_name + "相救。小友，我们今日是初见。";
                        if (rescuer != id && has_journey_event(db_, id, "sun_witness", snap.generation))
                            snap.rescue_memory = "上次你也在墓前。老身现在已能提灯走动了，多谢惦记。";
                    }
                }
                std::string equipped_weapon;
                auto result = build_life_snapshot(id, snap, equipped_weapon);
                const bool was_empty = life_presence_.empty();
                const std::int64_t seen = (old != life_presence_.end()) ? old->second.seen : now;
                if (was_empty) world_seen_ = now;
                life_presence_.insert_or_assign(id, Presence{connection, seen, std::move(closed), snap.scene, snap.tile, raw_name, snap.generation, std::move(equipped_weapon)});
                result["world_step_us"] = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count();
                return result;
            }
        }
    }

    DbTransaction tx(db_);
    if (!admit(control)) return error("request_timeout");
    if (verb != "look") {
        if (auto prior = replay(id, request, "life", input)) return *prior;
    }
    {
        CachedStatement create(db_, "INSERT OR IGNORE INTO life_actor(player) VALUES(?)");
        create.bind(1, id);
        create.write();
    }
    std::int64_t active_until = world_seen_;
    std::vector<std::int64_t> departed;
    for (const auto& [player, presence] : life_presence_) {
        const auto ended = presence.closed ? presence.closed->load() : 0;
        const auto until = ended ? std::min<std::int64_t>(ended, now) : now;
        active_until = std::max(active_until, until);
        if (ended || player == id) {
            const auto delta = std::max<std::int64_t>(0, until - presence.seen);
            if (delta > 0) {
                CachedStatement age(db_, "UPDATE life_actor SET age_ms=age_ms+? WHERE player=?");
                age.bind(1, delta);
                age.bind(2, player);
                age.write();
            }
        }
        if (ended) departed.push_back(player);
    }
    auto old = life_presence_.find(id);
    if (old != life_presence_.end() && old->second.connection > connection)
        return error("session_superseded");
    if (active_until > world_seen_) {
        CachedStatement clock(db_, "UPDATE life_world SET elapsed=elapsed+? WHERE id=1");
        clock.bind(1, active_until - world_seen_);
        clock.write();
    }
    std::int64_t orig_generation = 0, orig_lived = 0, orig_herbs = 0, orig_coins = 0;
    std::int64_t orig_hp = 0, orig_sword = 0, orig_fragment = 0, orig_family = 0, orig_helped = 0;
    std::int64_t elapsed = 0, ripe = 0;
    std::string orig_scene;
    std::string raw_name;
    {
        CachedStatement actor(db_, "SELECT life,age_ms,scene,herbs,coins,hp,sword,fragment,family,helped,elapsed,ripe,p.display_name "
                                   "FROM life_actor a JOIN quest_players p ON p.id=a.player CROSS JOIN life_world WHERE a.player=?");
        actor.bind(1, id);
        if (!actor.row()) return error("invalid_session");
        orig_generation = actor.integer(0);
        orig_lived = actor.integer(1);
        orig_scene = actor.text(2);
        orig_herbs = actor.integer(3);
        orig_coins = actor.integer(4);
        orig_hp = actor.integer(5);
        orig_sword = actor.integer(6);
        orig_fragment = actor.integer(7);
        orig_family = actor.integer(8);
        orig_helped = actor.integer(9);
        elapsed = actor.integer(10);
        ripe = actor.integer(11);
        raw_name = actor.text(12);
    }
    auto generation = orig_generation, lived = orig_lived, herbs = orig_herbs, coins = orig_coins;
    auto hp = orig_hp, sword = orig_sword, fragment = orig_fragment, family = orig_family, helped = orig_helped;
    auto scene = orig_scene;
    const auto name = raw_name.empty() ? (generation == 1 ? "杨过" : "一位旅人") : raw_name;
    const auto schedule = [&](const std::string& event, std::int64_t due) {
        CachedStatement appointment(db_, "INSERT OR IGNORE INTO life_appointments VALUES(?,?,?,?)");
        appointment.bind(1, id);
        appointment.bind(2, generation);
        appointment.bind(3, event);
        appointment.bind(4, due);
        appointment.write();
        return db_.changes() != 0;
    };
    const auto appointment = [&](const std::string& event) -> std::optional<std::int64_t> {
        CachedStatement query(db_, "SELECT due FROM life_appointments WHERE player=? AND life=? AND event=?");
        query.bind(1, id);
        query.bind(2, generation);
        query.bind(3, event);
        if (query.row()) return query.integer(0);
        return {};
    };
    {
        CachedStatement position(db_, "INSERT OR IGNORE INTO life_position(player) VALUES(?)");
        position.bind(1, id);
        position.write();
    }
    std::int64_t tile = 2, revision = 0;
    {
        CachedStatement read_position(db_, "SELECT tile,revision FROM life_position WHERE player=?");
        read_position.bind(1, id);
        read_position.row();
        tile = read_position.integer(0);
        revision = read_position.integer(1);
    }
    constexpr std::int64_t visible_radius = 2;
    if ((verb == "pick" || verb == "sell" || verb == "learn" || verb == "give" || verb == "watch" || verb == "risk") &&
        std::abs(tile - 3) > 1) return error("move_closer");
    std::string message;
    bool memory = false;
    bool won = false;
    std::string stance;
    {
        CachedStatement bout(db_, "SELECT stance FROM life_spar WHERE player=?");
        bout.bind(1, id);
        if (bout.row()) stance = bout.text(0);
    }
    const auto previous_stance = stance;
    if (verb != "look" && input["life"] != generation) return error("stale_life");
    std::string rescue;
    std::int64_t deadline = 0;
    std::string rescue_memory;
    std::string reporter;
    if (scene == "tomb" || scene == "market" || verb == "tomb") {
        std::int64_t rescuer = 0;
        std::int64_t rescuer_life = 0;
        std::string rescuer_name;
        {
            CachedStatement event(db_, "SELECT outcome,deadline,rescuer,rescuer_life,rescuer_name,reporter FROM sun_event WHERE id=1");
            event.row();
            rescue = event.text(0);
            deadline = event.integer(1);
            rescuer = event.integer(2);
            rescuer_life = event.integer(3);
            rescuer_name = event.text(4);
            reporter = event.text(5);
        }
        if (rescue == "wounded" && elapsed >= deadline) {
            db_.execute("UPDATE sun_event SET outcome='lost' WHERE id=1");
            rescue = "lost";
        }
        if (rescue == "saved") {
            rescue_memory = rescuer == id && rescuer_life == generation ?
                "当年蒙你送药，老身记得这份情。" : "老身曾蒙" + rescuer_name + "相救。小友，我们今日是初见。";
            if (rescuer != id && has_journey_event(db_, id, "sun_witness", generation))
                rescue_memory = "上次你也在墓前。老身现在已能提灯走动了，多谢惦记。";
        }
    }
    if (verb == "trail" || verb == "courtyard" || verb == "market" || verb == "tomb" || verb == "tomb_room" || is_remote(verb) || dwelling(verb) || expansion_scene(verb)) {
        if (!life_adjacent(scene, verb)) return error("use_mountain_trail");
        const auto exit = expansion_exit(scene, verb);
        if (exit && tile != *exit) return error("move_closer");
        const auto entrance = expansion_exit(verb, scene);
        if (verb == "cliff_pool" && scene == "heartbreak_cliff") message = "你落入崖底深潭，前方隐约可见水洞。";
        if (verb == "hidden_vale") message = "你穿过水洞，雾气之后是一座幽静的山谷。";
        if (verb == "city_wall" && load_siege(db_).started < 0) {
            CachedStatement start(db_, "UPDATE life_siege SET started=? WHERE id=1");
            start.bind(1, elapsed); start.write();
            message = "城头战鼓大作。郭靖与黄蓉赶到城墙，蒙古军正向襄阳城推进。";
        }
        if (scene != verb) stance.clear();
        scene = verb;
        tile = entrance.value_or(2);
    } else if (verb == "left" || verb == "right") {
        tile = std::clamp<std::int64_t>(tile + (verb == "left" ? -1 : 1), 0, 6);
    } else if (verb.rfind("weapon:", 0) == 0) {
        if (verb == "weapon:take:wall_spear" && scene == "city_wall" &&
            !wall_guard_weapon(db_, elapsed, load_siege(db_)).empty()) return error("weapon_unavailable");
        const auto result = life_weapon_action(db_, id, generation, scene, tile, verb);
        if (!result.value("ok", false)) return result;
        message = result.at("message");
    } else if (verb == "watch_eagle" && scene == "eagle_forest" && tile == 3) {
        message = elapsed % 120000 < 45000 ? "神雕振翅掠过山径，回头示意你去看前面的绝壁。" :
            "树根边留着羽毛和雕爪印，脚印向着溪声传来的方向延伸。";
    } else if (verb == "read_grave" && scene == "sword_tomb" && tile == 4) {
        message = "峭壁石台上压着几块石板。石刻记着剑主人一生换过的兵器。";
    } else if (verb == "study_heavy" && scene == "eagle_stream" && tile == 3) {
        {
            CachedStatement heavy(db_, "SELECT 1 FROM life_weapons WHERE id='heavy' AND owner=? AND life=?");
            heavy.bind(1, id); heavy.bind(2, generation);
            if (!heavy.row()) return error("weapon_missing");
        }
        if (!record_journey_event(db_, id, "heavy_form", generation)) return error("already_learned");
        message = "你借水势练习收剑，领会了重剑的基本运劲。";
    } else if (verb == "study_jade" && ((scene == "hidden_vale" && tile == 4) || (scene == "tomb_room" && tile == 4))) {
        if (!record_journey_event(db_, id, "jade_manual", generation)) return error("already_learned");
        message = "你研读了《玉女心经》的行步一篇，记下转身与收势的次序。";
    } else if (verb.rfind("siege:", 0) == 0 && scene == "city_wall") {
        const auto siege = load_siege(db_);
        if (siege.phase(elapsed) != "attack") return error("siege_closed");
        if ((verb == "siege:aid" && tile != 3) || (verb == "siege:supply" && tile != 4) ||
            (verb == "siege:guard" && tile != 2 && tile != 5)) return error("move_closer");
        const auto key = verb == "siege:guard" ? verb + std::to_string(tile) : verb;
        if (verb != "siege:aid" && verb != "siege:supply" && verb != "siege:guard") return error("life_action_unavailable");
        if (!record_journey_event(db_, id, key, generation)) return error("already_helped");
        if (verb == "siege:aid") {
            db_.execute("UPDATE life_siege SET aid=aid+1 WHERE id=1");
            message = "你把受伤守军送到内侧，郭靖腾出手来指挥增援。";
        } else if (verb == "siege:supply") {
            db_.execute("UPDATE life_siege SET supply=supply+1 WHERE id=1");
            message = "你将物资送到黄蓉手中，城墙上的守军得以继续坚守。";
        } else {
            db_.execute("UPDATE life_siege SET guard=guard+1 WHERE id=1");
            message = "你和守军逼退攀上城墙的敌人，稳住了一处城段。";
        }
    } else if (verb == "pick" && scene == "trail" && elapsed >= ripe) {
        ++herbs;
        ripe = elapsed + 30000;
        CachedStatement crop(db_, "UPDATE life_world SET ripe=? WHERE id=1");
        crop.bind(1, ripe);
        crop.write();
        message = "采得一株药草。";
    } else if (verb == "sell" && scene == "market" && herbs > 0) {
        --herbs; coins += 3; message = "掌柜付了三枚铜钱。";
        record_journey_event(db_, id, "herbs_sold", generation);
        if (schedule("buyer", elapsed + 60000)) {
            message += " 他请你下一轮带一株药来补货。";
        }
    } else if (verb == "buy_herb" && scene == "market" && std::abs(tile - 3) <= 1) {
        if (coins < 3) return error("coins_required");
        coins -= 3;
        ++herbs;
        message = "你买下一株药草。";
    } else if (((verb == "buyer" && scene == "market") || (verb == "mentor" && scene == "courtyard")) && std::abs(tile - 3) <= 1) {
        const auto due = appointment(verb);
        if (!due || elapsed < *due) return error("appointment_pending");
        const auto event = verb + "_completed";
        if (verb == "buyer" && herbs == 0) return error("herb_required");
        if (!record_journey_event(db_, id, event, generation)) return error("appointment_complete");
        if (verb == "buyer") {
            --herbs; coins += 5; message = "掌柜认出了你，按约付给你五枚铜钱补货。";
        } else if (generation == 1 || lived >= 9 * 60000) {
            sword = 1; message = "师兄腕伤已好，亲手教你一式回锋。此后切磋可用回锋应对低刺。";
        } else return error("life_action_unavailable");
    } else if (verb == "give" && scene == "courtyard" && herbs > 0) {
        --herbs; ++helped; message = "师兄收下药草，记住了你的恩情。";
        if (schedule("mentor", elapsed + 60000)) message += " 他请你在下一轮晨课后回来。";
    } else if (scene == "tomb" && std::abs(tile - 4) <= 1 &&
               (verb == "find_sun" || verb == "rescue_sun" || verb == "greet_sun")) {
        if (verb == "find_sun" && rescue == "unseen") {
            deadline = elapsed + 120000;
            CachedStatement start(db_, "UPDATE sun_event SET outcome='wounded',deadline=? WHERE id=1");
            start.bind(1, deadline);
            start.write();
            rescue = "wounded";
        }
        if (verb == "find_sun" && rescue == "wounded") record_journey_event(db_, id, "sun_injury", generation);
        if (verb == "rescue_sun") {
            if (rescue != "wounded") return error("rescue_closed");
            if (herbs == 0) return error("herb_required");
            --herbs;
            CachedStatement save_rescue(db_, "UPDATE sun_event SET outcome='saved',rescuer=?,rescuer_life=?,rescuer_name=? WHERE id=1");
            save_rescue.bind(1, id);
            save_rescue.bind(2, generation);
            save_rescue.bind(3, name);
            save_rescue.write();
            rescue = "saved";
            rescue_memory = "当年蒙你送药，老身记得这份情。";
            record_journey_event(db_, id, "sun_witness", generation);
            for (const auto& [peer, presence] : life_presence_)
                if (peer != id && presence.scene == "tomb" && std::abs(presence.tile - 4) <= visible_radius &&
                    (!presence.closed || !presence.closed->load()))
                    record_journey_event(db_, peer, "sun_witness", presence.life);
        }
        if (rescue == "lost") record_journey_event(db_, id, "sun_witness", generation);
        message = rescue == "wounded" ? "孙婆婆受伤了，快带一株药来。" :
                  rescue == "lost" ? "墓前留下了一盏灯。你来迟一步，孙婆婆已经离世。" : rescue_memory;
    } else if (verb == "report_sun" && scene == "market" && std::abs(tile - 3) <= 1) {
        if (!has_journey_event(db_, id, "sun_witness", generation)) return error("witness_required");
        CachedStatement report(db_, "UPDATE sun_event SET reporter=? WHERE id=1 AND reporter IS NULL");
        report.bind(1, name);
        report.write();
        if (db_.changes()) {
            reporter = name;
            message = "掌柜记下了你亲历的消息。";
        } else {
            message = "掌柜说他已听说这件事。";
        }
    } else if (verb == "recite" && scene == "courtyard" && tile <= 1) {
        message = generation == 1 ? "赵志敬：口诀倒背得熟。剑先搁着，看你师兄练。" :
                                    "赵志敬：小娃儿，先在廊下看着。";
    } else if (verb == "rest" && scene == "tomb_room" && std::abs(tile - 3) <= 1) {
        hp = 2;
        message = "运息渐平，体力恢复。";
    } else if (verb.rfind("journey:", 0) == 0) {
        const auto event = verb.substr(8);
        Growth journey;
        journey.scene = scene;
        if ((scene == "xiangyang" || scene == "city_wall") &&
            (event == "take_medicine" || event == "deliver_medicine")) {
            const bool defending = load_siege(db_).phase(elapsed) == "attack";
            if (scene == "xiangyang" && defending) return error("npc_unavailable");
            if (scene == "city_wall") {
                if (!defending) return error("npc_unavailable");
                if (tile != (event == "take_medicine" ? 3 : 4)) return error("move_closer");
                journey.scene = "xiangyang";
            }
        }
        auto result = journey_action(db_, id, journey, event, generation);
        if (!result.value("ok", false)) return result;
        message = result.at("event_reply");
        if (result.value("completed", false)) coins += 5;
    } else if (verb == "talk") {
        message = scene == "courtyard" && helped ? "师兄：上次是你替我送来的药，多谢。" :
                  generation == 1 ? "杨过，今日准备往哪里去？" : "小友，今日可有见闻？";
    } else if (verb == "learn" && scene == "courtyard" && (generation == 1 || lived >= 9 * 60000)) {
        sword = 1; message = "师父点拨，你学会一式重阳剑法。";
    } else if ((verb == "spar" || verb == "duck" || verb == "parry" || verb == "counter" || verb == "jade_step") && scene == "courtyard") {
        if (std::abs(tile - 3) > 1) return error("move_closer");
        if (verb == "spar") {
            if (!stance.empty()) return error("spar_in_progress");
            stance = revision % 2 == 0 ? "high" : "low";
            CachedStatement window(db_, "INSERT OR REPLACE INTO life_appointments VALUES(?,?, 'spar', ?)");
            window.bind(1, id);
            window.bind(2, generation);
            window.bind(3, elapsed + 12000);
            window.write();
            message = stance == "high" ? "师兄抬剑横扫，试着俯身避过。" : "师兄压低剑尖刺来，试着格开。";
        } else {
            if (stance.empty()) return error("spar_required");
            if (verb == "counter" && !sword) return error("skill_required");
            if (verb == "jade_step" && !has_journey_event(db_, id, "jade_manual", generation)) return error("skill_required");
            won = (stance == "high" && (verb == "duck" || verb == "counter")) || (stance == "low" && verb == "parry") ||
                  (verb == "counter" && has_journey_event(db_, id, "mentor_completed", generation)) || verb == "jade_step";
            const bool late = elapsed >= appointment("spar").value_or(elapsed + 1);
            if (late) won = false;
            stance.clear();
            message = late ? "出手晚了，师兄已经收剑。可再切磋一场。" :
                      won ? (verb == "counter" ? "你借来势回锋，师兄收剑认输。" :
                             verb == "jade_step" ? "你以古墓行步绕开剑锋，师兄收剑停手。" : "你接住来招，师兄收剑认输。") :
                      "这一式应对错了。师兄点到即止，示意你看清起手再试。";
        }
    } else if (verb == "watch" && scene == "courtyard") {
        memory = fragment != 0; fragment = 0;
        message = memory ? "这句口诀竟有些熟悉。你问起收势，师兄重新演示了一遍。" : "你看师兄慢慢演完一式。";
    } else if (verb == "risk" && scene == "trail") {
        if (--hp == 0) {
            CachedStatement drop(db_, "UPDATE life_weapons SET scene=?,tile=?,owner=NULL,life=0,equipped=0 WHERE owner=? AND life=?");
            drop.bind(1, scene); drop.bind(2, tile); drop.bind(3, id); drop.bind(4, generation); drop.write();
            ++generation; fragment = sword; sword = 0; hp = 2; lived = 0; herbs = 0; coins = 0; helped = 0;
            db_.execute("UPDATE life_random SET value=(1664525*value+1013904223)%4294967296 WHERE id=1");
            CachedStatement roll(db_, "SELECT value FROM life_random WHERE id=1");
            roll.row();
            family = 1 + (roll.integer(0) >> 30);
            scene = home_rooms.at(static_cast<std::size_t>(family - 1));
            tile = 2;
            message = "山险断送了此生。你在山下一户人家醒来，又是孩童。";
        } else message = "你从险坡滑落受伤，再往前可能丧命。";
    } else if (verb != "look") return error("life_action_unavailable");
    if (generation != orig_generation || lived != orig_lived || scene != orig_scene ||
        herbs != orig_herbs || coins != orig_coins || hp != orig_hp ||
        sword != orig_sword || fragment != orig_fragment || family != orig_family ||
        helped != orig_helped) {
        CachedStatement save(db_, "UPDATE life_actor SET life=?,age_ms=?,scene=?,herbs=?,coins=?,hp=?,sword=?,fragment=?,family=?,helped=? WHERE player=?");
        save.bind(1, generation); save.bind(2, lived); save.bind(3, scene); save.bind(4, herbs); save.bind(5, coins);
        save.bind(6, hp); save.bind(7, sword); save.bind(8, fragment); save.bind(9, family); save.bind(10, helped);
        save.bind(11, id); save.write();
    }
    if (verb != "look") {
        CachedStatement update_position(db_, "UPDATE life_position SET tile=?,revision=? WHERE player=?");
        update_position.bind(1, tile);
        update_position.bind(2, ++revision);
        update_position.bind(3, id);
        update_position.write();
    }
    if (stance != previous_stance) {
        CachedStatement store(db_, "INSERT OR REPLACE INTO life_spar VALUES(?,?)");
        store.bind(1, id);
        store.bind(2, stance);
        store.write();
    }
    LifeSnapshot snap;
    snap.generation = generation;
    snap.lived = lived;
    snap.herbs = herbs;
    snap.coins = coins;
    snap.hp = hp;
    snap.sword = sword;
    snap.family = family;
    snap.helped = helped;
    snap.elapsed = elapsed;
    snap.ripe = ripe;
    snap.tile = tile;
    snap.revision = revision;
    snap.deadline = deadline;
    snap.scene = scene;
    snap.stance = stance;
    snap.message = message;
    snap.rescue = rescue;
    snap.rescue_memory = rescue_memory;
    snap.reporter = reporter;
    snap.memory = memory;
    snap.won = won;
    snap.is_look = (verb == "look");

    std::string equipped_weapon;
    auto result = build_life_snapshot(id, snap, equipped_weapon);
    if (verb != "look") save_request(db_, id, request, "life", input, result);
    tx.commit();
    world_seen_ = now;
    for (auto player : departed) life_presence_.erase(player);
    life_presence_.insert_or_assign(id, Presence{connection, now, std::move(closed), scene, tile, raw_name, generation, std::move(equipped_weapon)});
    result["world_step_us"] = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count();
    return result;
}

}  // namespace zhongnan
