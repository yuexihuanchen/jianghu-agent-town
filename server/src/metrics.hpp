#pragma once

#include <atomic>
#include <cstdint>

#include <nlohmann/json.hpp>

namespace zhongnan {

using Json = nlohmann::json;

struct ServerMetrics {
    std::atomic<std::uint64_t> active_connections{0};
    std::atomic<std::uint64_t> total_connections{0};
    std::atomic<std::uint64_t> rejected_per_ip{0};
    std::atomic<std::uint64_t> requests_total{0};
    std::atomic<std::uint64_t> requests_ok{0};
    std::atomic<std::uint64_t> requests_error{0};
    std::atomic<std::uint64_t> busy_rejections{0};
    std::atomic<std::uint64_t> db_read_total{0};
    std::atomic<std::uint64_t> db_write_total{0};
    std::atomic<std::uint64_t> rpc_total{0};
    std::atomic<std::uint64_t> rpc_cancelled{0};
    std::atomic<std::uint64_t> push_events_sent{0};

    Json snapshot() const {
        return {
            {"active_connections", active_connections.load(std::memory_order_relaxed)},
            {"total_connections", total_connections.load(std::memory_order_relaxed)},
            {"rejected_per_ip", rejected_per_ip.load(std::memory_order_relaxed)},
            {"requests_total", requests_total.load(std::memory_order_relaxed)},
            {"requests_ok", requests_ok.load(std::memory_order_relaxed)},
            {"requests_error", requests_error.load(std::memory_order_relaxed)},
            {"busy_rejections", busy_rejections.load(std::memory_order_relaxed)},
            {"db_read_total", db_read_total.load(std::memory_order_relaxed)},
            {"db_write_total", db_write_total.load(std::memory_order_relaxed)},
            {"rpc_total", rpc_total.load(std::memory_order_relaxed)},
            {"rpc_cancelled", rpc_cancelled.load(std::memory_order_relaxed)},
            {"push_events_sent", push_events_sent.load(std::memory_order_relaxed)},
        };
    }
};

}  // namespace zhongnan
