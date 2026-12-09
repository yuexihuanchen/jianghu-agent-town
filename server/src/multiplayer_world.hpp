#pragma once

#include "db_connection.hpp"
#include "idempotency_store.hpp"
#include "world_config.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace zhongnan {

using Json = nlohmann::json;
class RequestControl;

struct PeerPush {
    std::uint64_t connection;
    Json event;
};

class MultiplayerWorld {
public:
    MultiplayerWorld(DbConnection& db, const WorldConfig& config, IdempotencyStore& idempotency);

    static Json life_guide_on(DbConnection& conn, std::int64_t player);

    Json life_guide(std::int64_t player);
    Json life(std::int64_t player, std::uint64_t connection, const std::string& request,
              const Json& input, RequestControl* control,
              std::shared_ptr<std::atomic<std::int64_t>> closed = {},
              std::vector<PeerPush>* out_pushes = nullptr);
    Json life_dialogue_context(std::int64_t player, std::int64_t life, const std::string& npc);
    Json finish_life_chat(std::int64_t player, const std::string& id, const Json& input,
                          const std::string& npc, const Json& response, RequestControl* control);

private:
    struct Presence {
        std::uint64_t connection;
        std::int64_t seen;
        std::shared_ptr<std::atomic<std::int64_t>> closed;
        std::string scene;
        std::int64_t tile;
        std::string name;
        std::int64_t life;
        std::int64_t age;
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

    bool life_adjacent(const std::string& from, const std::string& to) const;
    Json build_life_snapshot(std::int64_t id, const LifeSnapshot& snap, std::string& equipped_weapon);

    using Clock = std::chrono::steady_clock;

    DbConnection& db_;
    const WorldConfig& config_;
    IdempotencyStore& idempotency_;
    std::map<std::int64_t, Presence> life_presence_;
    std::int64_t world_seen_ = 0;
};

}  // namespace zhongnan
