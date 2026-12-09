#include "idempotency_store.hpp"

namespace zhongnan {

std::optional<Json> IdempotencyStore::lookup(DbConnection& db, std::int64_t player,
                                             const std::string& request_id,
                                             const std::string& op,
                                             const Json& input) const {
    CachedStatement query(db,
        "SELECT operation, input, response FROM quest_requests WHERE player = ? AND request_id = ?");
    query.bind(1, player);
    query.bind(2, request_id);
    if (!query.row()) return std::nullopt;
    if (query.text(0) != op || query.text(1) != input.dump()) {
        return Json{{"ok", false}, {"error", "id_conflict"}};
    }
    return Json::parse(query.text(2));
}

void IdempotencyStore::record(DbConnection& db, std::int64_t player,
                              const std::string& request_id, const std::string& op,
                              const Json& input, const Json& response) {
    CachedStatement insert(db,
        "INSERT INTO quest_requests(player, request_id, operation, input, response, seq) "
        "VALUES (?, ?, ?, ?, ?, COALESCE((SELECT MAX(seq) FROM quest_requests WHERE player = ?), 0) + 1)");
    insert.bind(1, player);
    insert.bind(2, request_id);
    insert.bind(3, op);
    insert.bind(4, input.dump());
    insert.bind(5, response.dump());
    insert.bind(6, player);
    insert.write();

    auto& writes = writes_since_prune_[player];
    if (++writes >= kAutoPruneInterval) {
        writes = 0;
        prune_player(db, player, kDefaultMaxRows);
    }
}

std::size_t IdempotencyStore::prune_player(DbConnection& db, std::int64_t player,
                                           std::size_t max_rows) {
    CachedStatement prune(db,
        "DELETE FROM quest_requests "
        "WHERE player = ? "
        "AND request_id NOT IN ("
            "SELECT request_id FROM quest_requests "
            "WHERE player = ? "
            "ORDER BY seq DESC, request_id DESC "
            "LIMIT ?"
        ") "
        "AND NOT EXISTS ("
            "SELECT 1 FROM quest_memory m "
            "WHERE m.player = quest_requests.player "
            "AND m.request_id = quest_requests.request_id"
        ")");
    prune.bind(1, player);
    prune.bind(2, player);
    prune.bind(3, static_cast<std::int64_t>(max_rows));
    prune.write();
    const int deleted = db.changes();
    return deleted > 0 ? static_cast<std::size_t>(deleted) : 0u;
}

}  // namespace zhongnan
