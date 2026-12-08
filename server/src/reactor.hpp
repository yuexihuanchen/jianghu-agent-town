#pragma once

#include "request_control.hpp"
#include "work_queue.hpp"

#include <cstdint>
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace zhongnan {

using Json = nlohmann::json;

struct Request {
    std::uint64_t connection;
    std::string id;
    std::string op;
    std::optional<std::int64_t> player;
    Json input;
    std::shared_ptr<std::atomic<std::int64_t>> closed_ms;
    std::shared_ptr<RequestControl> control;
};

Json error(std::string code);
Json success();

class Reactor {
public:
    using RequestHandler = std::function<void(std::shared_ptr<const Request>)>;

    Reactor(std::uint16_t port, std::chrono::milliseconds chat_timeout, RequestHandler handler, const std::string& address);
    ~Reactor();
    Reactor(const Reactor&) = delete;
    Reactor& operator=(const Reactor&) = delete;

    void run();
    void stop();
    // Job counts are reactor-owned. Workers return completions through post().
    bool reserve_job();
    void release_job();
    void post(Task completion);
    bool is_pending(const Request& request) const;
    void finish(const Request& request, Json reply, std::optional<std::int64_t> bind = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

void block_shutdown_signals();

}  // namespace zhongnan
