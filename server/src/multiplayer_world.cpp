#include "multiplayer_world.hpp"
#include "request_control.hpp"
#include "single_player_service.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace zhongnan {
namespace {

constexpr std::array<std::string_view, 4> home_yards{
    "home_yard_1", "home_yard_2", "home_yard_3", "home_yard_4"};
constexpr std::array<std::string_view, 4> home_rooms{
    "home_room_1", "home_room_2", "home_room_3", "home_room_4"};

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

std::string life_memory_key(std::int64_t life, const std::string& npc) {
    return "life:" + std::to_string(life) + ":" + npc;
}

std::string resolve_display_name(const std::string& raw_name, std::int64_t generation) {
    return raw_name.empty() ? (generation == 1 ? "杨过" : "一位旅人") : raw_name;
}

std::int64_t compute_age(std::int64_t generation, std::int64_t lived) {
    return (generation == 1 ? 15 : 7) + lived / 60000;
}

bool dwelling(std::string_view scene) {
    return scene == "village_lane" ||
           std::find(home_yards.begin(), home_yards.end(), scene) != home_yards.end() ||
           std::find(home_rooms.begin(), home_rooms.end(), scene) != home_rooms.end();
}

struct Siege {
    std::int64_t started = -1;
    int aid = 0, supply = 0, guard = 0;
    std::string phase(std::int64_t time) const {
        if (started < 0) return "peace";
        if (guard >= 2 && aid + supply >= 2) return "held";
        return time - started >= 120000 ? "retreat" : "attack";
    }
};

Siege load_siege(DbConnection& db) {
    CachedStatement read(db, "SELECT started,aid,supply,guard FROM life_siege WHERE id=1");
    read.row();
    return {read.integer(0), static_cast<int>(read.integer(1)),
            static_cast<int>(read.integer(2)), static_cast<int>(read.integer(3))};
}

Json scene_residents(std::string_view scene, std::int64_t elapsed, int tomb_visitors, bool attack) {
    Json residents = Json::array();
    const auto add = [&](const char* id, std::string_view place, int tile, const char* work) {
        if (scene == place) residents.push_back({{"id", id}, {"tile", tile}, {"activity", work}});
    };
    const auto time = elapsed % 360000;
    if (time >= 240000) add("keeper", "hidden_vale", 4, "tend");
    else if (time >= 180000 || tomb_visitors >= 3) add("keeper", "tomb", 5, "listen");
    else add("keeper", "tomb_room", 3, "practice");
    add("eagle", time % 120000 < 45000 ? "eagle_forest" : "eagle_stream", 3, "scout");
    add("gongsun", "jueqing_valley", time % 120000 < 90000 ? 4 : 2, "tend");
    add("guo", attack ? "city_wall" : "xiangyang", attack ? 3 : 2, attack ? "defend" : "practice");
    add("huang", attack ? "city_wall" : "xiangyang", 4, attack ? "direct" : "tend");
    add("yelv", "city_wall", 2, attack ? "defend" : "scout");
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
        take.bind(1, player);
        take.bind(2, life);
        take.bind(3, weapon);
        take.write();
        return {{"ok", true}, {"message", "你拾起了" + name + "。"}};
    }
    if (item_owner != player || item_life != life) return error("weapon_unavailable");
    if (action == "drop") {
        CachedStatement drop(db, "UPDATE life_weapons SET owner=NULL,life=0,equipped=0,scene=?,tile=? WHERE id=?");
        drop.bind(1, scene);
        drop.bind(2, tile);
        drop.bind(3, weapon);
        drop.write();
        return {{"ok", true}, {"message", "你放下了" + name + "。"}};
    }
    if (action != "use") return error("invalid_request");
    CachedStatement equip(db, "UPDATE life_weapons SET equipped=(id=?) WHERE owner=? AND life=?");
    equip.bind(1, weapon);
    equip.bind(2, player);
    equip.bind(3, life);
    equip.write();
    const bool mastered = SinglePlayerService::has_journey_event(db, player, "heavy_form", life);
    const auto motion = weapon == "heavy"
        ? (mastered ? "你运劲收住了沉重的剑身。" : "剑势沉重，收势时险些失去平衡。")
        : "你试了试兵器的分量。";
    return {{"ok", true}, {"message", "你握住" + name + "。" + motion}};
}

std::string wall_guard_weapon(DbConnection& db, std::int64_t elapsed, const Siege& siege) {
    if (siege.phase(elapsed) != "attack") return {};
    CachedStatement spear(db, "SELECT 1 FROM life_weapons WHERE id='wall_spear' AND owner IS NULL AND scene='city_wall' AND tile=2");
    return spear.row() ? "wall_spear" : "";
}

}  // namespace

MultiplayerWorld::MultiplayerWorld(DbConnection& db, const WorldConfig& config,
                                   IdempotencyStore& idempotency)
    : db_(db), config_(config), idempotency_(idempotency) {}

bool MultiplayerWorld::life_adjacent(const std::string& from, const std::string& to) const {
    if (config_.is_expansion_scene(from) || config_.is_expansion_scene(to)) {
        return config_.expansion_exit(from, to).has_value();
    }
    if (!dwelling(from) && !dwelling(to)) {
        return SinglePlayerService::is_adjacent_scene(from, to);
    }
    if (from == to) return true;
    const auto connects = [&](std::string_view first, std::string_view second) {
        return (first == from && second == to) || (second == from && first == to);
    };
    if (connects("market", "village_lane")) return true;
    for (std::size_t index = 0; index < home_yards.size(); ++index) {
        if (connects("village_lane", home_yards[index]) || connects(home_yards[index], home_rooms[index]))
            return true;
    }
    return false;
}

Json MultiplayerWorld::life_guide_on(DbConnection& conn, std::int64_t player) {
    std::int64_t life = 0;
    std::int64_t sword = 0;
    {
        CachedStatement actor(conn, "SELECT life,sword FROM life_actor WHERE player=?");
        actor.bind(1, player);
        if (!actor.row()) return error("invalid_session");
        life = actor.integer(0);
        sword = actor.integer(1);
    }
    const auto completed = [&](std::string_view event) {
        return SinglePlayerService::has_journey_event(conn, player, event, life);
    };
    int trials = 0;
    for (const auto* event : {"show_form", "ask_herbs", "deliver_medicine", "explain_path"})
        if (completed(event)) ++trials;
    const int chapter = sword == 0 ? 1 : !completed("jade_manual") ? 2 :
        !completed("report_errand") ? 3 : trials < 4 ? 4 : 5;
    return {{"ok", true}, {"life", life}, {"chapter", chapter}, {"trials", trials}};
}

Json MultiplayerWorld::life_guide(std::int64_t player) {
    return life_guide_on(db_, player);
}

Json MultiplayerWorld::life_dialogue_context(std::int64_t player, std::int64_t life, const std::string& npc) {
    Json result{{"history", SinglePlayerService::recent_dialogue(db_, player, life_memory_key(life, npc))}};
    const auto* resident = config_.find_journey_npc(npc);
    if (resident != nullptr && !resident->witnessed_event.empty() &&
        SinglePlayerService::has_journey_event(db_, player, resident->witnessed_event, life)) {
        result["event"] = resident->witnessed_event;
    }
    return result;
}

Json MultiplayerWorld::finish_life_chat(std::int64_t player, const std::string& id, const Json& input,
                                        const std::string& npc, const Json& response, RequestControl* control) {
    DbTransaction transaction(db_);
    if (auto prior = idempotency_.lookup(db_, player, id, "life_chat", input)) return *prior;
    if (!admit(control)) return error("request_timeout");
    idempotency_.record(db_, player, id, "life_chat", input, response);
    if (!response.value("degraded", true)) {
        SinglePlayerService::save_dialogue(db_, player, id,
                                           life_memory_key(input.at("life").get<std::int64_t>(), npc),
                                           string_field(input, "message"),
                                           string_field(response, "message"));
    }
    transaction.commit();
    return response;
}

Json MultiplayerWorld::build_life_snapshot(std::int64_t id, const LifeSnapshot& snap, std::string& equipped_weapon) {
    constexpr std::int64_t visible_radius = 2;
    constexpr std::size_t snapshot_limit = 24;
    Json peers = Json::array();
    std::vector<std::pair<std::int64_t, std::int64_t>> nearby;
    std::size_t online_count = 1;
    for (const auto& [peer, presence] : life_presence_) {
        if (peer == id || (presence.closed && presence.closed->load())) continue;
        ++online_count;
        if (presence.scene != snap.scene) continue;
        const auto distance = std::abs(presence.tile - snap.tile);
        if (distance <= visible_radius) nearby.emplace_back(distance, peer);
    }
    const auto count = std::min(snapshot_limit, nearby.size());
    std::partial_sort(nearby.begin(), nearby.begin() + static_cast<std::ptrdiff_t>(count), nearby.end());
    for (std::size_t i = 0; i < count; ++i) {
        const auto peer = nearby[i].second;
        const auto& presence = life_presence_.at(peer);
        peers.push_back({{"id", peer},
                         {"name", presence.name},
                         {"tile", presence.tile},
                         {"weapon", presence.weapon},
                         {"life", presence.life},
                         {"age", presence.age}});
    }
    const auto actor_age = compute_age(snap.generation, snap.lived);
    Json result = {{"ok", true}, {"self_id", id}, {"online_count", online_count},
                   {"life", snap.generation}, {"age", actor_age},
                   {"year", snap.elapsed / 60000}, {"scene", snap.scene}, {"herbs", snap.herbs}, {"coins", snap.coins},
                   {"hp", snap.hp}, {"sword", snap.sword}, {"family", snap.family}, {"ripe", snap.elapsed >= snap.ripe},
                   {"memory", snap.memory}, {"stance", snap.stance}, {"won", snap.won}, {"peers", peers},
                   {"message", snap.message}, {"helped", snap.helped}, {"tile", snap.tile}, {"revision", snap.revision}};
    std::string guard_weapon;
    if (snap.scene == "courtyard") {
        result["jade_step"] = SinglePlayerService::has_journey_event(db_, id, "jade_manual", snap.generation);
    }
    if (config_.is_expansion_scene(snap.scene) || snap.scene == "tomb" || snap.scene == "tomb_room" ||
        snap.scene == "jueqing_valley" || snap.scene == "xiangyang") {
        const auto siege = (snap.scene == "city_wall" || snap.scene == "xiangyang") ? load_siege(db_) : Siege{};
        const auto phase = siege.phase(snap.elapsed);
        const auto visitors = (snap.scene == "tomb" || snap.scene == "tomb_room") ? std::count_if(
            life_presence_.begin(), life_presence_.end(),
            [&](const auto& entry) {
                const auto& presence = entry.second;
                return entry.first != id && presence.scene == "tomb_room" &&
                       (!presence.closed || !presence.closed->load());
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
    if (snap.is_look && snap.scene == "market") {
        result["sold_herbs"] = SinglePlayerService::has_journey_event(db_, id, "herbs_sold", snap.generation);
    }
    if (snap.scene == "tomb") {
        result["rescue"] = snap.rescue;
        result["rescue_seconds"] = std::max<std::int64_t>(0, (snap.deadline - snap.elapsed + 999) / 1000);
        if (snap.rescue == "saved") result["sun_greeting"] = snap.rescue_memory;
    }
    if (snap.scene == "tomb" || snap.scene == "market") {
        result["sun_knowledge"] = SinglePlayerService::has_journey_event(db_, id, "sun_witness", snap.generation)
            ? "outcome"
            : SinglePlayerService::has_journey_event(db_, id, "sun_injury", snap.generation) ? "injury" : "none";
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
        if (due && !SinglePlayerService::has_journey_event(db_, id, topic + "_completed", snap.generation))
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

Json MultiplayerWorld::life(std::int64_t id, std::uint64_t connection, const std::string& request,
                            const Json& input, RequestControl* control,
                            std::shared_ptr<std::atomic<std::int64_t>> closed,
                            std::vector<PeerPush>* out_pushes) {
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
                        if (rescuer != id && SinglePlayerService::has_journey_event(db_, id, "sun_witness", snap.generation))
                            snap.rescue_memory = "上次你也在墓前。老身现在已能提灯走动了，多谢惦记。";
                    }
                }
                std::string equipped_weapon;
                auto result = build_life_snapshot(id, snap, equipped_weapon);
                const bool was_empty = life_presence_.empty();
                const std::int64_t seen = (old != life_presence_.end()) ? old->second.seen : now;
                if (was_empty) world_seen_ = now;
                life_presence_.insert_or_assign(
                    id, Presence{connection, seen, std::move(closed), snap.scene, snap.tile,
                                 resolve_display_name(raw_name, snap.generation), snap.generation,
                                 compute_age(snap.generation, snap.lived),
                                 std::move(equipped_weapon)});
                result["world_step_us"] = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count();
                return result;
            }
        }
    }

    DbTransaction tx(db_);
    if (!admit(control)) return error("request_timeout");
    if (verb != "look") {
        if (auto prior = idempotency_.lookup(db_, id, request, "life", input)) return *prior;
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
    const auto name = resolve_display_name(raw_name, generation);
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
            if (rescuer != id && SinglePlayerService::has_journey_event(db_, id, "sun_witness", generation))
                rescue_memory = "上次你也在墓前。老身现在已能提灯走动了，多谢惦记。";
        }
    }
    if (verb == "trail" || verb == "courtyard" || verb == "market" || verb == "tomb" || verb == "tomb_room" ||
        SinglePlayerService::is_remote_scene(verb) || dwelling(verb) || config_.is_expansion_scene(verb)) {
        if (!life_adjacent(scene, verb)) return error("use_mountain_trail");
        const auto exit = config_.expansion_exit(scene, verb);
        if (exit && tile != *exit) return error("move_closer");
        const auto entrance = config_.expansion_exit(verb, scene);
        if (verb == "cliff_pool" && scene == "heartbreak_cliff") message = "你落入崖底深潭，前方隐约可见水洞。";
        if (verb == "hidden_vale") message = "你穿过水洞，雾气之后是一座幽静的山谷。";
        if (verb == "city_wall" && load_siege(db_).started < 0) {
            CachedStatement start(db_, "UPDATE life_siege SET started=? WHERE id=1");
            start.bind(1, elapsed);
            start.write();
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
            heavy.bind(1, id);
            heavy.bind(2, generation);
            if (!heavy.row()) return error("weapon_missing");
        }
        if (!SinglePlayerService::record_journey_event(db_, id, "heavy_form", generation)) return error("already_learned");
        message = "你借水势练习收剑，领会了重剑的基本运劲。";
    } else if (verb == "study_jade" && ((scene == "hidden_vale" && tile == 4) || (scene == "tomb_room" && tile == 4))) {
        if (!SinglePlayerService::record_journey_event(db_, id, "jade_manual", generation)) return error("already_learned");
        message = "你研读了《玉女心经》的行步一篇，记下转身与收势的次序。";
    } else if (verb.rfind("siege:", 0) == 0 && scene == "city_wall") {
        const auto siege = load_siege(db_);
        if (siege.phase(elapsed) != "attack") return error("siege_closed");
        if ((verb == "siege:aid" && tile != 3) || (verb == "siege:supply" && tile != 4) ||
            (verb == "siege:guard" && tile != 2 && tile != 5)) return error("move_closer");
        const auto key = verb == "siege:guard" ? verb + std::to_string(tile) : verb;
        if (verb != "siege:aid" && verb != "siege:supply" && verb != "siege:guard") return error("life_action_unavailable");
        if (!SinglePlayerService::record_journey_event(db_, id, key, generation)) return error("already_helped");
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
        --herbs;
        coins += 3;
        message = "掌柜付了三枚铜钱。";
        SinglePlayerService::record_journey_event(db_, id, "herbs_sold", generation);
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
        if (!SinglePlayerService::record_journey_event(db_, id, event, generation)) return error("appointment_complete");
        if (verb == "buyer") {
            --herbs;
            coins += 5;
            message = "掌柜认出了你，按约付给你五枚铜钱补货。";
        } else if (generation == 1 || lived >= 9 * 60000) {
            sword = 1;
            message = "师兄腕伤已好，亲手教你一式回锋。此后切磋可用回锋应对低刺。";
        } else return error("life_action_unavailable");
    } else if (verb == "give" && scene == "courtyard" && herbs > 0) {
        --herbs;
        ++helped;
        message = "师兄收下药草，记住了你的恩情。";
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
        if (verb == "find_sun" && rescue == "wounded") {
            SinglePlayerService::record_journey_event(db_, id, "sun_injury", generation);
        }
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
            SinglePlayerService::record_journey_event(db_, id, "sun_witness", generation);
            for (const auto& [peer, presence] : life_presence_)
                if (peer != id && presence.scene == "tomb" && std::abs(presence.tile - 4) <= visible_radius &&
                    (!presence.closed || !presence.closed->load()))
                    SinglePlayerService::record_journey_event(db_, peer, "sun_witness", presence.life);
        }
        if (rescue == "lost") SinglePlayerService::record_journey_event(db_, id, "sun_witness", generation);
        message = rescue == "wounded" ? "孙婆婆受伤了，快带一株药来。" :
                  rescue == "lost" ? "墓前留下了一盏灯。你来迟一步，孙婆婆已经离世。" : rescue_memory;
    } else if (verb == "report_sun" && scene == "market" && std::abs(tile - 3) <= 1) {
        if (!SinglePlayerService::has_journey_event(db_, id, "sun_witness", generation)) return error("witness_required");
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
        auto result = SinglePlayerService::journey_action(db_, id, journey, event, generation);
        if (!result.value("ok", false)) return result;
        message = result.at("event_reply");
        if (result.value("completed", false)) coins += 5;
    } else if (verb == "talk") {
        message = scene == "courtyard" && helped ? "师兄：上次是你替我送来的药，多谢。" :
                  generation == 1 ? "杨过，今日准备往哪里去？" : "小友，今日可有见闻？";
    } else if (verb == "learn" && scene == "courtyard" && (generation == 1 || lived >= 9 * 60000)) {
        sword = 1;
        message = "师父点拨，你学会一式重阳剑法。";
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
            if (verb == "jade_step" && !SinglePlayerService::has_journey_event(db_, id, "jade_manual", generation))
                return error("skill_required");
            won = (stance == "high" && (verb == "duck" || verb == "counter")) ||
                  (stance == "low" && verb == "parry") ||
                  (verb == "counter" && SinglePlayerService::has_journey_event(db_, id, "mentor_completed", generation)) ||
                  verb == "jade_step";
            const bool late = elapsed >= appointment("spar").value_or(elapsed + 1);
            if (late) won = false;
            stance.clear();
            message = late ? "出手晚了，师兄已经收剑。可再切磋一场。" :
                      won ? (verb == "counter" ? "你借来势回锋，师兄收剑认输。" :
                             verb == "jade_step" ? "你以古墓行步绕开剑锋，师兄收剑停手。" : "你接住来招，师兄收剑认输。") :
                      "这一式应对错了。师兄点到即止，示意你看清起手再试。";
        }
    } else if (verb == "watch" && scene == "courtyard") {
        memory = fragment != 0;
        fragment = 0;
        message = memory ? "这句口诀竟有些熟悉。你问起收势，师兄重新演示了一遍。" : "你看师兄慢慢演完一式。";
    } else if (verb == "risk" && scene == "trail") {
        if (--hp == 0) {
            CachedStatement drop(db_, "UPDATE life_weapons SET scene=?,tile=?,owner=NULL,life=0,equipped=0 WHERE owner=? AND life=?");
            drop.bind(1, scene);
            drop.bind(2, tile);
            drop.bind(3, id);
            drop.bind(4, generation);
            drop.write();
            ++generation;
            fragment = sword;
            sword = 0;
            hp = 2;
            lived = 0;
            herbs = 0;
            coins = 0;
            helped = 0;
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
        save.bind(1, generation);
        save.bind(2, lived);
        save.bind(3, scene);
        save.bind(4, herbs);
        save.bind(5, coins);
        save.bind(6, hp);
        save.bind(7, sword);
        save.bind(8, fragment);
        save.bind(9, family);
        save.bind(10, helped);
        save.bind(11, id);
        save.write();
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
    if (verb != "look") idempotency_.record(db_, id, request, "life", input, result);
    tx.commit();
    world_seen_ = now;
    const auto actor_age = compute_age(generation, lived);
    if (out_pushes != nullptr && !departed.empty()) {
        for (auto dropped : departed) {
            const auto dit = life_presence_.find(dropped);
            if (dit == life_presence_.end()) continue;
            const auto& dropped_scene = dit->second.scene;
            for (const auto& [peer, presence] : life_presence_) {
                if (peer == dropped || presence.scene != dropped_scene) continue;
                if (presence.closed && presence.closed->load()) continue;
                out_pushes->push_back(PeerPush{
                    presence.connection,
                    Json{{"event", "peer_left"}, {"scene", dropped_scene}, {"actor_id", dropped}},
                });
            }
        }
    }
    for (auto player : departed) life_presence_.erase(player);
    const auto resolved_name = resolve_display_name(raw_name, generation);
    if (out_pushes != nullptr) {
        if (scene != orig_scene) {
            for (const auto& [peer, presence] : life_presence_) {
                if (peer == id || presence.scene != orig_scene) continue;
                if (presence.closed && presence.closed->load()) continue;
                out_pushes->push_back(PeerPush{
                    presence.connection,
                    Json{{"event", "peer_left"}, {"scene", orig_scene}, {"actor_id", id}},
                });
            }
        }
        const char* event_type = nullptr;
        if (verb == "left" || verb == "right") {
            event_type = "peer_moved";
        } else if (scene != orig_scene) {
            event_type = "peer_entered";
        } else if (verb.rfind("weapon:", 0) == 0) {
            event_type = "peer_weapon";
        } else if (verb.rfind("siege:", 0) == 0) {
            event_type = "peer_siege";
        }
        if (event_type != nullptr) {
            for (const auto& [peer, presence] : life_presence_) {
                if (peer == id || presence.scene != scene) continue;
                if (presence.closed && presence.closed->load()) continue;
                if (std::abs(presence.tile - tile) > visible_radius) continue;
                out_pushes->push_back(PeerPush{
                    presence.connection,
                    Json{
                        {"event", event_type},
                        {"scene", scene},
                        {"actor_id", id},
                        {"name", resolved_name},
                        {"tile", tile},
                        {"weapon", equipped_weapon},
                        {"life", generation},
                        {"age", actor_age},
                    },
                });
            }
        }
    }
    life_presence_.insert_or_assign(
        id, Presence{connection, now, std::move(closed), scene, tile,
                     resolved_name, generation, actor_age,
                     std::move(equipped_weapon)});
    result["world_step_us"] = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started).count();
    return result;
}

}  // namespace zhongnan
