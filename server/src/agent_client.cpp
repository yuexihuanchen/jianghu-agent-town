#include "agent_client.hpp"

#include <grpcpp/grpcpp.h>
#include "agent.grpc.pb.h"

#include <condition_variable>
#include <exception>
#include <iostream>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace zhongnan {
namespace {

using Kind = AgentDecision::Kind;
namespace wire = agent::v1;

std::shared_ptr<grpc::Channel> loopback_channel(std::uint16_t port) {
    grpc::ChannelArguments arguments;
    arguments.SetInt(GRPC_ARG_ENABLE_HTTP_PROXY, 0);
    arguments.SetMaxReceiveMessageSize(4096);
    arguments.SetMaxSendMessageSize(10 * 1024);
    return grpc::CreateCustomChannel("127.0.0.1:" + std::to_string(port),
                                     grpc::InsecureChannelCredentials(), arguments);
}

wire::Tool tool_for(const std::string& name) {
    if (name == "get_training_status") return wire::GET_TRAINING_STATUS;
    if (name == "request_trial_token") return wire::REQUEST_TRIAL_TOKEN;
    return wire::TOOL_UNSPECIFIED;
}

AgentDecision read_decision(const wire::AgentDecision& response,
                            const std::string& request_id,
                            bool has_tool_result) {
    if (response.request_id() != request_id) return {Kind::invalid, {}};
    switch (response.action_case()) {
    case wire::AgentDecision::kReply:
        if (!response.reply().empty() && response.reply().size() <= 1024 &&
            response.reply().find(char{0}) == std::string::npos) {
            return {Kind::reply, response.reply()};
        }
        break;
    case wire::AgentDecision::kTool:
        if (has_tool_result) break;
        if (response.tool() == wire::GET_TRAINING_STATUS) return {Kind::get_training_status, {}};
        if (response.tool() == wire::REQUEST_TRIAL_TOKEN) return {Kind::request_trial_token, {}};
        break;
    default:
        break;
    }
    return {Kind::invalid, {}};
}

AgentDecision translate_status(bool ok,
                               const grpc::Status& status,
                               const wire::AgentDecision& response,
                               const std::string& request_id,
                               bool has_tool_result) {
    if (!ok) return {Kind::cancelled, {}};
    if (status.ok()) return read_decision(response, request_id, has_tool_result);
    switch (status.error_code()) {
    case grpc::StatusCode::CANCELLED:
        return {Kind::cancelled, {}};
    case grpc::StatusCode::DEADLINE_EXCEEDED:
        return {Kind::timeout, {}};
    case grpc::StatusCode::INVALID_ARGUMENT:
        return {Kind::invalid, {}};
    default:
        return {Kind::unavailable, {}};
    }
}

}  // namespace

struct AgentCancelHandle::State {
    std::mutex mu;
    bool finished = false;
    bool cancelled = false;
    grpc::ClientContext* context = nullptr;

    void cancel() {
        std::lock_guard<std::mutex> lock(mu);
        if (!finished && !cancelled && context != nullptr) {
            cancelled = true;
            context->TryCancel();
        }
    }
};

AgentCancelHandle::AgentCancelHandle(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

void AgentCancelHandle::cancel() {
    if (state_) state_->cancel();
}

struct AgentClient::Impl {
    struct AsyncCall {
        std::string request_id;
        bool has_tool_result = false;
        wire::AgentTurn request;
        wire::AgentDecision response;
        grpc::ClientContext context;
        grpc::Status status;
        std::unique_ptr<grpc::ClientAsyncResponseReader<wire::AgentDecision>> rpc;
        std::shared_ptr<AgentCancelHandle::State> cancel_state;
        std::function<void(AgentDecision)> on_done;
    };

    explicit Impl(std::uint16_t port)
        : stub(wire::AgentService::NewStub(loopback_channel(port))),
          cq_thread([this] { poll_loop(); }) {}

    ~Impl() {
        std::vector<std::shared_ptr<AgentCancelHandle::State>> pending;
        {
            std::lock_guard<std::mutex> lock(active_mu);
            shutting_down = true;
            pending.reserve(active_calls.size());
            for (const auto& entry : active_calls) {
                pending.push_back(entry.second->cancel_state);
            }
        }
        for (const auto& state : pending) {
            if (state) state->cancel();
        }
        cq.Shutdown();
        if (cq_thread.joinable()) {
            cq_thread.join();
        }
    }

    void poll_loop() {
        void* tag = nullptr;
        bool ok = false;
        while (cq.Next(&tag, &ok)) {
            std::shared_ptr<AsyncCall> call;
            {
                std::lock_guard<std::mutex> lock(active_mu);
                auto it = active_calls.find(tag);
                if (it != active_calls.end()) {
                    call = std::move(it->second);
                    active_calls.erase(it);
                }
            }
            if (!call) continue;
            {
                std::lock_guard<std::mutex> lock(call->cancel_state->mu);
                call->cancel_state->finished = true;
                call->cancel_state->context = nullptr;
            }
            auto decision = translate_status(ok, call->status, call->response,
                                             call->request_id, call->has_tool_result);
            auto callback = std::move(call->on_done);
            call.reset();
            if (callback) {
                try {
                    callback(std::move(decision));
                } catch (const std::exception& e) {
                    std::cerr << "agent callback failed: " << e.what() << '\n';
                } catch (...) {
                    std::cerr << "agent callback failed: unknown exception\n";
                }
            }
        }
    }

    grpc::CompletionQueue cq;
    std::unique_ptr<wire::AgentService::Stub> stub;
    std::mutex active_mu;
    bool shutting_down = false;
    std::unordered_map<void*, std::shared_ptr<AsyncCall>> active_calls;
    std::thread cq_thread;
};

AgentClient::AgentClient(std::uint16_t port) : impl_(std::make_unique<Impl>(port)) {}
AgentClient::~AgentClient() = default;

AgentDecision AgentClient::decide(const AgentTurn& turn, std::chrono::milliseconds timeout) const {
    struct SyncWait {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        AgentDecision decision{Kind::unavailable, {}};
    };
    auto wait = std::make_shared<SyncWait>();
    (void)decide_async(turn, timeout, [wait](AgentDecision decision) {
        {
            std::lock_guard<std::mutex> lock(wait->mu);
            wait->decision = std::move(decision);
            wait->done = true;
        }
        wait->cv.notify_one();
    });
    std::unique_lock<std::mutex> lock(wait->mu);
    wait->cv.wait(lock, [&wait] { return wait->done; });
    return std::move(wait->decision);
}

std::shared_ptr<AgentCancelHandle> AgentClient::decide_async(
    const AgentTurn& turn,
    std::chrono::milliseconds timeout,
    std::function<void(AgentDecision)> on_done) const {
    auto noop_handle = std::shared_ptr<AgentCancelHandle>(new AgentCancelHandle(nullptr));
    if (timeout <= std::chrono::milliseconds::zero()) {
        if (on_done) on_done({Kind::timeout, {}});
        return noop_handle;
    }

    wire::AgentTurn request;
    request.set_request_id(turn.request_id);
    request.set_npc(turn.npc);
    request.set_quest_state(turn.quest_state);
    request.set_message(turn.message);
    for (const auto& entry : turn.history) request.add_history(entry);
    if (turn.tool_result) {
        const auto tool = tool_for(turn.tool_result->name);
        if (tool == wire::TOOL_UNSPECIFIED) {
            if (on_done) on_done({Kind::invalid, {}});
            return noop_handle;
        }
        auto* result = request.mutable_tool_result();
        result->set_tool(tool);
        result->set_success(turn.tool_result->success);
        result->set_detail(turn.tool_result->detail);
    }

    auto call = std::make_shared<Impl::AsyncCall>();
    call->request_id = turn.request_id;
    call->has_tool_result = turn.tool_result.has_value();
    call->request = std::move(request);
    call->on_done = std::move(on_done);
    call->cancel_state = std::make_shared<AgentCancelHandle::State>();
    call->cancel_state->context = &call->context;
    call->context.set_deadline(std::chrono::system_clock::now() + timeout);

    Kind early_kind = Kind::cancelled;
    {
        std::lock_guard<std::mutex> lock(impl_->active_mu);
        if (!impl_->shutting_down) {
            call->rpc = impl_->stub->PrepareAsyncDecideNextAction(&call->context, call->request, &impl_->cq);
            if (call->rpc) {
                void* tag = call.get();
                auto handle = std::shared_ptr<AgentCancelHandle>(new AgentCancelHandle(call->cancel_state));
                impl_->active_calls.emplace(tag, call);
                call->rpc->StartCall();
                call->rpc->Finish(&call->response, &call->status, tag);
                return handle;
            }
            early_kind = Kind::unavailable;
        }
    }

    {
        std::lock_guard<std::mutex> lock(call->cancel_state->mu);
        call->cancel_state->finished = true;
        call->cancel_state->context = nullptr;
    }
    auto callback = std::move(call->on_done);
    call.reset();
    if (callback) callback({early_kind, {}});
    return noop_handle;
}

}  // namespace zhongnan
