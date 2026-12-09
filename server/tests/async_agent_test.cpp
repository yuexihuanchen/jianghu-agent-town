#include "agent_client.hpp"
#include "request_control.hpp"

#include <grpcpp/grpcpp.h>
#include "agent.grpc.pb.h"

#ifdef ZHONGNAN_USE_GTEST_COMPAT
#include "gtest_compat.hpp"
#else
#include <gtest/gtest.h>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;
using Kind = zhongnan::AgentDecision::Kind;

class FakeAgentService final : public zhongnan::agent::v1::AgentService::Service {
public:
    explicit FakeAgentService(int delay_ms) : delay_ms_(delay_ms) {}

    grpc::Status DecideNextAction(grpc::ServerContext* context,
                                  const zhongnan::agent::v1::AgentTurn* request,
                                  zhongnan::agent::v1::AgentDecision* response) override {
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds(delay_ms_.load());
        while (std::chrono::steady_clock::now() < deadline) {
            if (context->IsCancelled()) {
                return grpc::Status(grpc::StatusCode::CANCELLED, "cancelled");
            }
            std::this_thread::sleep_for(10ms);
        }
        if (context->IsCancelled()) {
            return grpc::Status(grpc::StatusCode::CANCELLED, "cancelled");
        }
        response->set_request_id(request->request_id());
        response->set_reply("echo:" + request->request_id());
        return grpc::Status::OK;
    }

private:
    std::atomic<int> delay_ms_;
};

class LocalAgentServer {
public:
    explicit LocalAgentServer(int delay_ms) : service_(delay_ms) {
        grpc::ServerBuilder builder;
        builder.AddListeningPort("127.0.0.1:0", grpc::InsecureServerCredentials(), &port_);
        builder.SetSyncServerOption(grpc::ServerBuilder::SyncServerOption::MIN_POLLERS, 4);
        builder.SetSyncServerOption(grpc::ServerBuilder::SyncServerOption::MAX_POLLERS, 48);
        builder.RegisterService(&service_);
        server_ = builder.BuildAndStart();
    }

    ~LocalAgentServer() {
        if (server_) {
            server_->Shutdown(std::chrono::system_clock::now() + 500ms);
            server_->Wait();
        }
    }

    std::uint16_t port() const { return static_cast<std::uint16_t>(port_); }
    bool started() const { return server_ != nullptr && port_ > 0; }

private:
    FakeAgentService service_;
    int port_ = 0;
    std::unique_ptr<grpc::Server> server_;
};

zhongnan::AgentTurn make_turn(const std::string& id) {
    zhongnan::AgentTurn turn;
    turn.request_id = id;
    turn.npc = "instructor";
    turn.quest_state = "untrained";
    turn.message = "hello";
    return turn;
}

TEST(AsyncAgentTest, ThirtyTwoConcurrentSlowRpcsCompleteWithoutBlocking) {
    LocalAgentServer server(250);
    ASSERT_TRUE(server.started());

    constexpr std::size_t kCount = 32;
    std::mutex mu;
    std::condition_variable cv;
    std::size_t completed = 0;
    std::vector<zhongnan::AgentDecision> results(kCount, {Kind::unavailable, {}});
    zhongnan::AgentClient client(server.port());

    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kCount; ++i) {
        const auto id = "req-" + std::to_string(i);
        (void)client.decide_async(
            make_turn(id), 2000ms,
            [&mu, &cv, &completed, &results, i](zhongnan::AgentDecision decision) {
                {
                    std::lock_guard<std::mutex> lock(mu);
                    results[i] = std::move(decision);
                    ++completed;
                }
                cv.notify_all();
            });
    }

    {
        std::unique_lock<std::mutex> lock(mu);
        ASSERT_TRUE(cv.wait_until(lock, std::chrono::system_clock::now() + 4000ms,
                                  [&] { return completed == kCount; }));
    }
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

    EXPECT_LT(elapsed_ms, 1500);
    for (std::size_t i = 0; i < kCount; ++i) {
        EXPECT_EQ(static_cast<int>(results[i].kind), static_cast<int>(Kind::reply));
        EXPECT_EQ(results[i].reply, "echo:req-" + std::to_string(i));
    }
}

TEST(AsyncAgentTest, CancelHandleAbortsInFlightRpcPromptly) {
    LocalAgentServer server(5000);
    ASSERT_TRUE(server.started());

    std::mutex mu;
    std::condition_variable cv;
    bool done = false;
    zhongnan::AgentDecision result{Kind::unavailable, {}};
    zhongnan::AgentClient client(server.port());

    const auto start = std::chrono::steady_clock::now();
    auto handle = client.decide_async(
        make_turn("cancel-me"), 5000ms,
        [&mu, &cv, &done, &result](zhongnan::AgentDecision decision) {
            {
                std::lock_guard<std::mutex> lock(mu);
                result = std::move(decision);
                done = true;
            }
            cv.notify_one();
        });
    ASSERT_TRUE(handle != nullptr);

    std::this_thread::sleep_for(30ms);
    handle->cancel();

    {
        std::unique_lock<std::mutex> lock(mu);
        ASSERT_TRUE(cv.wait_until(lock, std::chrono::system_clock::now() + 2000ms, [&] { return done; }));
    }
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

    EXPECT_LT(elapsed_ms, 400);
    EXPECT_EQ(static_cast<int>(result.kind), static_cast<int>(Kind::cancelled));
}

TEST(AsyncAgentTest, RequestControlCancelPropagatesToGrpc) {
    LocalAgentServer server(5000);
    ASSERT_TRUE(server.started());

    std::mutex mu;
    std::condition_variable cv;
    bool done = false;
    zhongnan::AgentDecision result{Kind::unavailable, {}};
    zhongnan::RequestControl control(zhongnan::Clock::now() + 5s);
    zhongnan::AgentClient client(server.port());

    const auto start = std::chrono::steady_clock::now();
    auto handle = client.decide_async(
        make_turn("control-cancel"), 5000ms,
        [&mu, &cv, &done, &result](zhongnan::AgentDecision decision) {
            {
                std::lock_guard<std::mutex> lock(mu);
                result = std::move(decision);
                done = true;
            }
            cv.notify_one();
        });
    ASSERT_TRUE(handle != nullptr);
    control.on_cancel([handle] { handle->cancel(); });

    std::this_thread::sleep_for(30ms);
    control.cancel();

    {
        std::unique_lock<std::mutex> lock(mu);
        ASSERT_TRUE(cv.wait_until(lock, std::chrono::system_clock::now() + 2000ms, [&] { return done; }));
    }
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

    EXPECT_LT(elapsed_ms, 400);
    EXPECT_EQ(static_cast<int>(result.kind), static_cast<int>(Kind::cancelled));

    // Registering on_cancel on an already-cancelled RequestControl invokes immediately.
    bool invoked_immediately = false;
    control.on_cancel([&] { invoked_immediately = true; });
    EXPECT_TRUE(invoked_immediately);

    // begin_commit clears on_cancel so subsequent cancel() does not invoke it.
    zhongnan::RequestControl committed(zhongnan::Clock::now() + 5s);
    bool invoked_after_commit = false;
    committed.on_cancel([&] { invoked_after_commit = true; });
    EXPECT_TRUE(committed.begin_commit());
    committed.cancel();
    EXPECT_FALSE(invoked_after_commit);

    // Registering on_cancel on an already-expired (deadline-passed) RequestControl invokes immediately.
    zhongnan::RequestControl expired(zhongnan::Clock::now() - 1ms);
    bool invoked_on_expired = false;
    expired.on_cancel([&] { invoked_on_expired = true; });
    EXPECT_TRUE(invoked_on_expired);
    EXPECT_TRUE(expired.expired());

    // Registering on_cancel after begin_commit() does NOT invoke even after cancel() or deadline expiry.
    zhongnan::RequestControl committed_late(zhongnan::Clock::now() + 10ms);
    EXPECT_TRUE(committed_late.begin_commit());
    bool invoked_registered_after_commit = false;
    committed_late.on_cancel([&] { invoked_registered_after_commit = true; });
    committed_late.cancel();
    EXPECT_FALSE(invoked_registered_after_commit);
    std::this_thread::sleep_for(20ms);
    bool invoked_after_commit_and_deadline = false;
    committed_late.on_cancel([&] { invoked_after_commit_and_deadline = true; });
    EXPECT_FALSE(invoked_after_commit_and_deadline);
}

TEST(AsyncAgentTest, CallbackExceptionDoesNotBreakPollerOrSubsequentRpcs) {
    LocalAgentServer server(10);
    ASSERT_TRUE(server.started());

    std::mutex mu;
    std::condition_variable cv;
    bool first_fired = false;
    bool second_done = false;
    zhongnan::AgentDecision second_result{Kind::unavailable, {}};
    zhongnan::AgentClient client(server.port());

    (void)client.decide_async(
        make_turn("throws-std"), 2000ms,
        [&mu, &cv, &first_fired](zhongnan::AgentDecision) {
            {
                std::lock_guard<std::mutex> lock(mu);
                first_fired = true;
            }
            cv.notify_one();
            throw std::runtime_error("intentional callback failure");
        });

    {
        std::unique_lock<std::mutex> lock(mu);
        ASSERT_TRUE(cv.wait_until(lock, std::chrono::system_clock::now() + 2000ms, [&] { return first_fired; }));
    }

    (void)client.decide_async(
        make_turn("after-throw"), 2000ms,
        [&mu, &cv, &second_done, &second_result](zhongnan::AgentDecision decision) {
            {
                std::lock_guard<std::mutex> lock(mu);
                second_result = std::move(decision);
                second_done = true;
            }
            cv.notify_one();
        });

    {
        std::unique_lock<std::mutex> lock(mu);
        ASSERT_TRUE(cv.wait_until(lock, std::chrono::system_clock::now() + 2000ms, [&] { return second_done; }));
    }
    EXPECT_EQ(static_cast<int>(second_result.kind), static_cast<int>(Kind::reply));
    EXPECT_EQ(second_result.reply, "echo:after-throw");
}

TEST(AsyncAgentTest, DestructorCleanlyDrainsInFlightRpcs) {
    LocalAgentServer server(5000);
    ASSERT_TRUE(server.started());

    constexpr std::size_t kCount = 8;
    std::atomic<std::size_t> completed{0};
    std::atomic<std::size_t> non_replies{0};

    auto client = std::make_unique<zhongnan::AgentClient>(server.port());
    for (std::size_t i = 0; i < kCount; ++i) {
        (void)client->decide_async(
            make_turn("drain-" + std::to_string(i)), 5000ms,
            [&completed, &non_replies](zhongnan::AgentDecision decision) {
                if (decision.kind != Kind::reply) {
                    ++non_replies;
                }
                ++completed;
            });
    }

    std::this_thread::sleep_for(30ms);
    const auto start = std::chrono::steady_clock::now();
    client.reset();
    const auto elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

    EXPECT_LT(elapsed_ms, 500);
    EXPECT_EQ(completed.load(), kCount);
    EXPECT_EQ(non_replies.load(), kCount);
}

}  // namespace
