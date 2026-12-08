#pragma once

#include "db_connection.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace zhongnan {

using Json = nlohmann::json;
class RequestControl;

// Owned by the database worker. All methods run on that worker unless static.
class Quest {
public:
    explicit Quest(const char* path, std::optional<std::uint32_t> world_seed = std::nullopt);
    ~Quest();

    const std::string& path() const noexcept { return db_.path(); }
    DbConnection& connection() noexcept { return db_; }
    int total_changes() const noexcept { return db_.total_changes(); }

    static std::optional<std::int64_t> resume_on(DbConnection& conn, const std::string& token);
    static Json state_on(DbConnection& conn, std::int64_t player);
    static Json life_guide_on(DbConnection& conn, std::int64_t player);

    Json guest(RequestControl* control = nullptr);
    std::optional<std::int64_t> resume(const std::string& token);
    Json state(std::int64_t player);
    Json life_guide(std::int64_t player);
    Json life(std::int64_t player, std::uint64_t connection, const std::string& request,
              const Json& input, RequestControl* control,
              std::shared_ptr<std::atomic<std::int64_t>> closed = {});

    Json dialogue_context(std::int64_t player, const std::string& npc);
    Json memory(std::int64_t player, const std::string& npc);
    Json life_dialogue_context(std::int64_t player, std::int64_t life, const std::string& npc);
    Json finish_life_chat(std::int64_t player, const std::string& id, const Json& input,
                          const std::string& npc, const Json& response, RequestControl* control);
    bool record_probe(const std::string& id, const std::string& reply, RequestControl* control = nullptr);

    std::optional<Json> replay(std::int64_t player, const std::string& id, const std::string& op,
                               const Json& input);
    Json perform(std::int64_t player, std::uint64_t connection, const std::string& id, const std::string& op,
                 const Json& input, RequestControl* control = nullptr);
    Json cultivate(std::int64_t player, std::uint64_t connection, const std::string& id,
                   const std::string& op, const Json& input, RequestControl* control);
    Json chat_tool(std::int64_t player, const std::string& id, const Json& input,
                   const std::string& tool, RequestControl* control = nullptr);
    Json finish_chat(std::int64_t player, const std::string& id, const Json& input,
                     const Json& response, RequestControl* control = nullptr);

private:
    struct Presence {
        std::uint64_t connection;
        std::int64_t seen;
        std::shared_ptr<std::atomic<std::int64_t>> closed;
        std::string scene;
        std::int64_t tile;
        std::string name;
        std::int64_t life;
        std::string weapon;
    };

    struct LifeSnapshot {
        std::int64_t generation = 1;
        std::int64_t lived = 0;
        std::int64_t herbs = 0;
        std::int64_t coins = 0;
        std::int64_t hp = 2;
        std::int64_t sword = 0;
        std::int64_t family = 0;
        std::int64_t helped = 0;
        std::int64_t elapsed = 0;
        std::int64_t ripe = 0;
        std::int64_t tile = 2;
        std::int64_t revision = 0;
        std::int64_t deadline = 0;
        std::string scene;
        std::string stance;
        std::string message;
        std::string rescue;
        std::string rescue_memory;
        std::string reporter;
        bool memory = false;
        bool won = false;
        bool is_look = false;
    };

    Json build_life_snapshot(std::int64_t id, const LifeSnapshot& snap, std::string& equipped_weapon);
    Json recent_dialogue(std::int64_t player, const std::string& key);
    bool is_meditating(std::int64_t player, std::uint64_t connection) const;
    Json refresh_replayed_growth(Json response, std::int64_t player, std::uint64_t connection);

    using Clock = std::chrono::steady_clock;
    struct OnlineTraining {
        std::uint64_t connection;
        Clock::time_point updated;
        bool meditating;
    };

    DbConnection db_;
    std::map<std::int64_t, Presence> life_presence_;
    std::int64_t world_seen_ = 0;
    std::map<std::int64_t, OnlineTraining> online_training_;
    Clock::time_point next_training_cleanup_ = Clock::time_point::min();
};

}  // namespace zhongnan
