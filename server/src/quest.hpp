#pragma once

#include "db_connection.hpp"
#include "idempotency_store.hpp"
#include "multiplayer_world.hpp"
#include "single_player_service.hpp"
#include "world_config.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
    const WorldConfig& world_config() const noexcept { return config_; }
    IdempotencyStore& idempotency_store() noexcept { return idempotency_; }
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
              std::shared_ptr<std::atomic<std::int64_t>> closed = {},
              std::vector<PeerPush>* out_pushes = nullptr);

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
    DbConnection db_;
    const WorldConfig config_;
    IdempotencyStore idempotency_;
    SinglePlayerService single_player_;
    MultiplayerWorld multiplayer_;
};

}  // namespace zhongnan
