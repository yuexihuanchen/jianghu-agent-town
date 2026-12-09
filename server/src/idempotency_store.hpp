#pragma once

#include "db_connection.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace zhongnan {

using Json = nlohmann::json;

class IdempotencyStore {
public:
    static constexpr std::size_t kDefaultMaxRows = 200;
    static constexpr std::size_t kAutoPruneInterval = 64;

    std::optional<Json> lookup(DbConnection& db, std::int64_t player,
                               const std::string& request_id, const std::string& op,
                               const Json& input) const;

    void record(DbConnection& db, std::int64_t player,
                const std::string& request_id, const std::string& op,
                const Json& input, const Json& response);

    std::size_t prune_player(DbConnection& db, std::int64_t player,
                             std::size_t max_rows = kDefaultMaxRows);

private:
    std::map<std::int64_t, std::size_t> writes_since_prune_;
};

}  // namespace zhongnan
