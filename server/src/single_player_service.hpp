#pragma once

#include "db_connection.hpp"
#include "idempotency_store.hpp"
#include "world_config.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace zhongnan {

using Json = nlohmann::json;
class RequestControl;

struct Growth {
    int inner_milli = 0;
    int outer = 0;
    int elixirs = 0;
    std::string scene;

    bool has_sword = false;
    bool sword_equipped = false;
    bool knows_jade = false;
    bool knows_huashan = false;
    std::vector<std::string> events;

    Json snapshot(bool meditating) const;
};

class SinglePlayerService {
public:
    SinglePlayerService(DbConnection& db, const WorldConfig& config, IdempotencyStore& idempotency);

    static void init_schema(DbConnection& db, std::optional<std::uint32_t> world_seed);
    static std::optional<std::int64_t> resume_on(DbConnection& conn, const std::string& token);
    static Json state_on(DbConnection& conn, std::int64_t player);

    static bool is_remote_scene(std::string_view scene);
    static bool is_adjacent_scene(const std::string& from, const std::string& to);
    static bool has_journey_event(DbConnection& db, std::int64_t player,
                                  std::string_view event, std::int64_t life = 0);
    static bool record_journey_event(DbConnection& db, std::int64_t player,
                                     const std::string& event, std::int64_t life = 0);
    static Json journey_action(DbConnection& db, std::int64_t player, Growth& growth,
                               const std::string& event, std::int64_t life = 0);
    static void save_dialogue(DbConnection& db, std::int64_t player, const std::string& id,
                              const std::string& npc, const std::string& user,
                              const std::string& assistant);
    static Json recent_dialogue(DbConnection& db, std::int64_t player, const std::string& key);

    Json guest(RequestControl* control = nullptr);
    std::optional<std::int64_t> resume(const std::string& token);
    Json state(std::int64_t player);
    Json dialogue_context(std::int64_t player, const std::string& npc);
    Json memory(std::int64_t player, const std::string& npc);
    bool record_probe(const std::string& id, const std::string& reply, RequestControl* control = nullptr);

    Json perform(std::int64_t player, std::uint64_t connection, const std::string& id,
                 const std::string& op, const Json& input, RequestControl* control = nullptr);
    Json cultivate(std::int64_t player, std::uint64_t connection, const std::string& id,
                   const std::string& op, const Json& input, RequestControl* control);
    Json chat_tool(std::int64_t player, const std::string& id, const Json& input,
                   const std::string& tool, RequestControl* control = nullptr);
    Json finish_chat(std::int64_t player, const std::string& id, const Json& input,
                     const Json& response, RequestControl* control = nullptr);

private:
    bool valid_chat(const Json& input) const;
    void save_chat(std::int64_t player, const std::string& id, const Json& input, const Json& response);
    bool is_meditating(std::int64_t player, std::uint64_t connection) const;
    Json refresh_replayed_growth(Json response, std::int64_t player, std::uint64_t connection);

    using Clock = std::chrono::steady_clock;
    struct OnlineTraining {
        std::uint64_t connection;
        Clock::time_point updated;
        bool meditating;
    };

    DbConnection& db_;
    const WorldConfig& config_;
    IdempotencyStore& idempotency_;
    std::map<std::int64_t, OnlineTraining> online_training_;
    Clock::time_point next_training_cleanup_ = Clock::time_point::min();
};

}  // namespace zhongnan
