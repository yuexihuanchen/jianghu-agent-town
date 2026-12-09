#include "quest.hpp"

#include <utility>

namespace zhongnan {

Quest::Quest(const char* path, std::optional<std::uint32_t> world_seed)
    : db_(path, DbConnection::Mode::read_write),
      config_(WorldConfig::load_or_default()),
      idempotency_(),
      single_player_(db_, config_, idempotency_),
      multiplayer_(db_, config_, idempotency_) {
    SinglePlayerService::init_schema(db_, world_seed);
}

Quest::~Quest() = default;

std::optional<std::int64_t> Quest::resume_on(DbConnection& conn, const std::string& token) {
    return SinglePlayerService::resume_on(conn, token);
}

Json Quest::state_on(DbConnection& conn, std::int64_t player) {
    return SinglePlayerService::state_on(conn, player);
}

Json Quest::life_guide_on(DbConnection& conn, std::int64_t player) {
    return MultiplayerWorld::life_guide_on(conn, player);
}

Json Quest::guest(RequestControl* control) {
    return single_player_.guest(control);
}

std::optional<std::int64_t> Quest::resume(const std::string& token) {
    return single_player_.resume(token);
}

Json Quest::state(std::int64_t player) {
    return single_player_.state(player);
}

Json Quest::life_guide(std::int64_t player) {
    return multiplayer_.life_guide(player);
}

Json Quest::life(std::int64_t player, std::uint64_t connection, const std::string& request,
                 const Json& input, RequestControl* control,
                 std::shared_ptr<std::atomic<std::int64_t>> closed,
                 std::vector<PeerPush>* out_pushes) {
    return multiplayer_.life(player, connection, request, input, control, std::move(closed), out_pushes);
}

Json Quest::dialogue_context(std::int64_t player, const std::string& npc) {
    return single_player_.dialogue_context(player, npc);
}

Json Quest::memory(std::int64_t player, const std::string& npc) {
    return single_player_.memory(player, npc);
}

Json Quest::life_dialogue_context(std::int64_t player, std::int64_t life, const std::string& npc) {
    return multiplayer_.life_dialogue_context(player, life, npc);
}

Json Quest::finish_life_chat(std::int64_t player, const std::string& id, const Json& input,
                             const std::string& npc, const Json& response, RequestControl* control) {
    return multiplayer_.finish_life_chat(player, id, input, npc, response, control);
}

bool Quest::record_probe(const std::string& id, const std::string& reply, RequestControl* control) {
    return single_player_.record_probe(id, reply, control);
}

std::optional<Json> Quest::replay(std::int64_t player, const std::string& id, const std::string& op,
                                  const Json& input) {
    return idempotency_.lookup(db_, player, id, op, input);
}

Json Quest::perform(std::int64_t player, std::uint64_t connection, const std::string& id,
                    const std::string& op, const Json& input, RequestControl* control) {
    return single_player_.perform(player, connection, id, op, input, control);
}

Json Quest::cultivate(std::int64_t player, std::uint64_t connection, const std::string& id,
                      const std::string& op, const Json& input, RequestControl* control) {
    return single_player_.cultivate(player, connection, id, op, input, control);
}

Json Quest::chat_tool(std::int64_t player, const std::string& id, const Json& input,
                      const std::string& tool, RequestControl* control) {
    return single_player_.chat_tool(player, id, input, tool, control);
}

Json Quest::finish_chat(std::int64_t player, const std::string& id, const Json& input,
                        const Json& response, RequestControl* control) {
    return single_player_.finish_chat(player, id, input, response, control);
}

}  // namespace zhongnan
