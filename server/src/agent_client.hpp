#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace zhongnan {

struct AgentToolResult {
    std::string name;
    bool success;
    std::string detail;
};

struct AgentTurn {
    std::string request_id;
    std::string npc;
    std::string quest_state;
    std::string message;
    std::vector<std::string> history;
    std::optional<AgentToolResult> tool_result;
};

struct AgentDecision {
    enum class Kind {
        reply,
        get_training_status,
        request_trial_token,
        unavailable,
        timeout,
        invalid,
        cancelled,
    };

    Kind kind;
    std::string reply;
};

class AgentCancelHandle {
public:
    void cancel();

private:
    friend class AgentClient;
    struct State;
    explicit AgentCancelHandle(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

class AgentClient {
public:
    explicit AgentClient(std::uint16_t port);
    ~AgentClient();
    AgentClient(const AgentClient&) = delete;
    AgentClient& operator=(const AgentClient&) = delete;

    AgentDecision decide(const AgentTurn& turn, std::chrono::milliseconds timeout) const;
    std::shared_ptr<AgentCancelHandle> decide_async(
        const AgentTurn& turn,
        std::chrono::milliseconds timeout,
        std::function<void(AgentDecision)> on_done) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace zhongnan
