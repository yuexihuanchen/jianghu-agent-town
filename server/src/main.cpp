#include "agent_client.hpp"
#include "logger.hpp"
#include "metrics.hpp"
#include "quest.hpp"
#include "reactor.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <charconv>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace zhongnan {
namespace {
using namespace std::chrono_literals;
using RequestPtr = std::shared_ptr<const Request>;
using Player = std::int64_t;

struct Response {
    Json data;
    std::optional<Player> bind = {};
    std::vector<PeerPush> pushes = {};
};

Response reply(Json data) { return {std::move(data)}; }

std::optional<std::string> field(const Json& input, const char* key, std::size_t limit) {
    const auto value = input.find(key);
    if (value == input.end() || !value->is_string()) return {};
    auto text = value->get<std::string>();
    if (text.empty() || text.size() > limit || text.find('\0') != std::string::npos) return {};
    return text;
}

std::uint16_t parse_port(const std::string& text) {
    if (text.empty() || text.size() > 5 || text.find_first_not_of("0123456789") != std::string::npos) {
        throw std::runtime_error("invalid port");
    }
    const auto value = std::stoul(text);
    if (value == 0 || value > 65535) throw std::runtime_error("invalid port");
    return static_cast<std::uint16_t>(value);
}

std::uint64_t parse_timeout_ms(const std::string& text) {
    if (text.empty() || text.size() > 6 || text.find_first_not_of("0123456789") != std::string::npos) {
        throw std::runtime_error("invalid ZHONGNAN_AGENT_TIMEOUT_MS");
    }
    const auto value = std::stoull(text);
    if (value < 100 || value > 8000) {
        throw std::runtime_error("ZHONGNAN_AGENT_TIMEOUT_MS must be between 100 and 8000");
    }
    return value;
}

std::chrono::milliseconds agent_budget() {
    const auto* configured = std::getenv("ZHONGNAN_AGENT_TIMEOUT_MS");
    if (!configured) return 500ms;
    return std::chrono::milliseconds(parse_timeout_ms(configured));
}

class ReadPool {
public:
    ReadPool(const std::string& path, std::size_t count)
        : enabled_(path != ":memory:" && path.find("mode=memory") == std::string::npos) {
        if (!enabled_) return;
        connections_.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            connections_.push_back(std::make_unique<DbConnection>(path, DbConnection::Mode::read_only));
        }
    }

    bool enabled() const noexcept { return enabled_; }

    class Lease {
    public:
        Lease(ReadPool& pool, std::unique_ptr<DbConnection> conn)
            : pool_(&pool), conn_(std::move(conn)) {}
        ~Lease() {
            if (pool_ && conn_) pool_->release(std::move(conn_));
        }
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;

        DbConnection& operator*() noexcept { return *conn_; }
        DbConnection* operator->() noexcept { return conn_.get(); }

    private:
        ReadPool* pool_;
        std::unique_ptr<DbConnection> conn_;
    };

    Lease acquire() {
        std::unique_lock<std::mutex> lock(mutex_);
        available_.wait(lock, [this] { return !connections_.empty(); });
        auto conn = std::move(connections_.back());
        connections_.pop_back();
        return Lease(*this, std::move(conn));
    }

private:
    void release(std::unique_ptr<DbConnection> conn) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            connections_.push_back(std::move(conn));
        }
        available_.notify_one();
    }

    bool enabled_ = false;
    std::mutex mutex_;
    std::condition_variable available_;
    std::vector<std::unique_ptr<DbConnection>> connections_;
};

class Backend {
public:
    Backend(std::uint16_t game_port, std::uint16_t agent_port, const char* database, std::optional<std::uint32_t> seed, const std::string& address)
        : quest_(database, seed), read_pool_(quest_.path(), 2), rpc_budget_(agent_budget()),
          reactor_(game_port, std::max(3000ms, 2 * rpc_budget_ + 1000ms),
                   [this](RequestPtr request) { handle(request); }, address, 0, &metrics_),
          agent_(agent_port) {}

    void run() { reactor_.run(); }

private:
    using ChatKey = std::pair<Player, std::string>;
    struct Chat {
        AgentTurn turn;
        Json input;
        bool locked = false;
    };

    template <class Work, class Complete>
    void enqueue(WorkQueue& queue, const RequestPtr& request, Work work, Complete complete) {
        if (!reactor_.is_pending(*request)) {
            complete(std::nullopt, "request_timeout");
            return;
        }
        if (!reactor_.reserve_job()) {
            metrics_.busy_rejections.fetch_add(1, std::memory_order_relaxed);
            complete(std::nullopt, "busy");
            return;
        }
        if (!queue.push([this, request, work = std::move(work), complete]() mutable {
                using Result = decltype(work());
                std::optional<Result> result;
                const char* failure = "request_timeout";
                if (!request->control->expired()) {
                    try {
                        result.emplace(work());
                    } catch (const std::exception& e) {
                        failure = "internal_error";
                        Logger::error("worker", request->id, e.what());
                    } catch (...) {
                        failure = "internal_error";
                        Logger::error("worker", request->id, "unknown exception");
                    }
                }
                reactor_.post([this, result = std::move(result), complete = std::move(complete), failure]() mutable {
                    reactor_.release_job();
                    complete(std::move(result), failure);
                });
            })) {
            reactor_.release_job();
            metrics_.busy_rejections.fetch_add(1, std::memory_order_relaxed);
            complete(std::nullopt, "busy");
        }
    }

    template <class Work>
    void database(const RequestPtr& request, Work work) {
        metrics_.db_write_total.fetch_add(1, std::memory_order_relaxed);
        enqueue(db_, request, std::move(work), [this, request](std::optional<Response> result, const char* failure) {
            if (!result) result = reply(error(failure));
            auto pushes = std::move(result->pushes);
            reactor_.finish(*request, std::move(result->data), result->bind);
            for (auto& push : pushes) {
                if (reactor_.is_subscribed(push.connection) &&
                    reactor_.push_event(push.connection, std::move(push.event))) {
                    metrics_.push_events_sent.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }

    template <class Work>
    void database_read(const RequestPtr& request, Work work) {
        metrics_.db_read_total.fetch_add(1, std::memory_order_relaxed);
        if (!read_pool_.enabled()) {
            enqueue(db_, request, [this, work = std::move(work)]() mutable {
                return work(quest_.connection());
            }, [this, request](std::optional<Response> result, const char* failure) {
                if (!result) result = reply(error(failure));
                reactor_.finish(*request, std::move(result->data), result->bind);
            });
            return;
        }
        enqueue(db_read_, request, [this, work = std::move(work)]() mutable {
            auto conn = read_pool_.acquire();
            return work(*conn);
        }, [this, request](std::optional<Response> result, const char* failure) {
            if (!result) result = reply(error(failure));
            reactor_.finish(*request, std::move(result->data), result->bind);
        });
    }

    std::chrono::milliseconds rpc_timeout(const Request& request) const {
        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
            request.control->deadline() - Clock::now());
        return std::min(remaining, request.op == "ping" ? 500ms : rpc_budget_);
    }

    void enqueue_rpc(const RequestPtr& request, const AgentTurn& turn,
                     std::function<void(std::optional<AgentDecision>, const char*)> complete) {
        if (!reactor_.is_pending(*request)) {
            complete(std::nullopt, "request_timeout");
            return;
        }
        if (inflight_rpcs_ >= max_inflight_rpcs || !reactor_.reserve_job()) {
            metrics_.busy_rejections.fetch_add(1, std::memory_order_relaxed);
            complete(std::nullopt, "busy");
            return;
        }
        ++inflight_rpcs_;
        metrics_.rpc_total.fetch_add(1, std::memory_order_relaxed);
        auto handle = agent_.decide_async(
            turn, rpc_timeout(*request),
            [this, complete = std::move(complete)](AgentDecision decision) mutable {
                reactor_.post([this, decision = std::move(decision), complete = std::move(complete)]() mutable {
                    --inflight_rpcs_;
                    if (decision.kind == AgentDecision::Kind::cancelled) {
                        metrics_.rpc_cancelled.fetch_add(1, std::memory_order_relaxed);
                    }
                    reactor_.release_job();
                    complete(std::move(decision), nullptr);
                });
            });
        request->control->on_cancel([handle = std::move(handle)] {
            if (handle) handle->cancel();
        });
    }

    void probe(const RequestPtr& request) {
        if (!request->input.empty()) {
            reactor_.finish(*request, error("invalid_request"));
            return;
        }
        AgentTurn turn;
        turn.request_id = request->id;
        turn.npc = "probe";
        enqueue_rpc(request, turn, [this, request](std::optional<AgentDecision> result, const char* failure) {
            if (!result || result->kind != AgentDecision::Kind::reply) {
                reactor_.finish(*request, error(result ? "agent_unavailable" : failure));
                return;
            }
            database(request, [this, request, text = std::move(result->reply)] {
                if (!quest_.record_probe(request->id, text, request->control.get())) return reply(error("request_timeout"));
                return reply(Json{{"ok", true}, {"agent", text}, {"stored", true}});
            });
        });
    }

    void open_session(const RequestPtr& request) {
        if (request->player) {
            reactor_.finish(*request, error("already_bound"));
            return;
        }
        const bool resume = request->input.contains("token");
        const auto token = field(request->input, "token", 128);
        if (request->input.size() != static_cast<std::size_t>(resume) || (resume && !token)) {
            reactor_.finish(*request, error("invalid_request"));
            return;
        }
        if (token) {
            database_read(request, [token](DbConnection& conn) {
                auto player = Quest::resume_on(conn, *token);
                if (!player) return reply(error("invalid_token"));
                return Response{Json{{"ok", true}, {"token", *token}}, player};
            });
            return;
        }
        database(request, [this, request] {
            auto result = quest_.guest(request->control.get());
            if (!result.value("ok", false)) return reply(std::move(result));
            const auto player = result.at("player_id").get<Player>();
            result.erase("player_id");
            return Response{std::move(result), player};
        });
    }

    void complete_chat(const RequestPtr& request, const std::shared_ptr<Chat>& chat, Json result) {
        if (chat->locked) active_chats_.erase({*request->player, request->id});
        reactor_.finish(*request, std::move(result));
    }

    void persist_dialogue(const RequestPtr& request, const std::shared_ptr<Chat>& chat, Json response) {
        enqueue(db_, request, [this, request, chat, response = std::move(response)] {
            return quest_.finish_chat(*request->player, request->id, chat->input, response, request->control.get());
        }, [this, request, chat](std::optional<Json> result, const char* failure) {
            complete_chat(request, chat, result ? std::move(*result) : error(failure));
        });
    }

    void agent_turn(const RequestPtr& request, const std::shared_ptr<Chat>& chat) {
        enqueue_rpc(request, chat->turn,
                    [this, request, chat](std::optional<AgentDecision> decision, const char* failure) {
            if (!decision && failure && std::string_view(failure) == "busy") {
                complete_chat(request, chat, error(failure));
                return;
            }
            if (decision && decision->kind == AgentDecision::Kind::cancelled) {
                complete_chat(request, chat, error("request_timeout"));
                return;
            }
            if (decision && decision->kind == AgentDecision::Kind::reply) {
                auto result = success();
                result["reply"] = std::move(decision->reply);
                result["degraded"] = false;
                persist_dialogue(request, chat, std::move(result));
                return;
            }
            if (decision && (decision->kind == AgentDecision::Kind::get_training_status ||
                             decision->kind == AgentDecision::Kind::request_trial_token)) {
                call_tool(request, chat, decision->kind);
                return;
            }
            persist_dialogue(request, chat, Json{{"ok", true}, {"degraded", true},
                {"reply", "山中回音未至。可先查询进度，稍后再来。"}});
        });
    }

    void call_tool(const RequestPtr& request, const std::shared_ptr<Chat>& chat, AgentDecision::Kind kind) {
        const std::string tool = kind == AgentDecision::Kind::get_training_status ?
            "get_training_status" : "request_trial_token";
        enqueue(db_, request, [this, request, chat, tool] {
            return quest_.chat_tool(*request->player, request->id, chat->input, tool, request->control.get());
        }, [this, request, chat](std::optional<Json> result, const char* failure) {
            complete_chat(request, chat, result ? std::move(*result) : error(failure));
        });
    }

    void start_chat(const RequestPtr& request) {
        const auto npc = field(request->input, "npc", 24);
        const auto message = field(request->input, "message", 512);
        const bool has_intent = request->input.contains("intent");
        const auto intent = field(request->input, "intent", 24);
        if (request->input.size() != (has_intent ? 3u : 2u) || !npc || !message ||
            (has_intent && *npc != "instructor" && *npc != "keeper") ||
            (has_intent && (!intent || (*intent != "get_training_status" && *intent != "request_trial_token")))) {
            reactor_.finish(*request, error("invalid_request"));
            return;
        }
        auto chat = std::make_shared<Chat>();
        chat->input = request->input;
        chat->turn.request_id = request->id;
        chat->turn.npc = *npc;
        chat->turn.message = *message;
        if (!active_chats_.emplace(*request->player, request->id).second) {
            complete_chat(request, chat, error("busy"));
            return;
        }
        chat->locked = true;
        if (intent) {
            call_tool(request, chat, *intent == "get_training_status" ?
                AgentDecision::Kind::get_training_status : AgentDecision::Kind::request_trial_token);
            return;
        }
        enqueue(db_, request, [this, request, npc] {
            const auto player = *request->player;
            const auto previous = quest_.replay(player, request->id, request->op, request->input);
            if (previous) return Json{{"previous", *previous}};
            return quest_.dialogue_context(player, *npc);
        }, [this, request, chat](std::optional<Json> result, const char* failure) {
            if (result && result->contains("error")) {
                complete_chat(request, chat, std::move(*result));
                return;
            }
            if (!result || result->contains("previous")) {
                complete_chat(request, chat, result ? std::move((*result)["previous"]) : error(failure));
                return;
            }
            chat->turn.quest_state = (*result)["state"].value("stage", "");
            for (const auto& entry : (*result)["history"]) {
                chat->turn.history.push_back("玩家：" + entry.value("user", ""));
                chat->turn.history.push_back("NPC：" + entry.value("assistant", ""));
            }
            if (result->contains("evidence")) {
                if (chat->turn.history.size() >= 8)
                    chat->turn.history.erase(chat->turn.history.begin(), chat->turn.history.begin() + 2);
                chat->turn.history.push_back("我亲历或获报的事：" + result->at("evidence").get<std::string>());
            }
            agent_turn(request, chat);
        });
    }

    void life_chat(const RequestPtr& request) {
        const auto message = field(request->input, "message", 240);
        const bool named = request->input.contains("npc");
        const auto npc = field(request->input, "npc", 32);
        if (!message || (named && !npc) || request->input.size() != (named ? 3 : 2) || !request->input.contains("life") ||
            !request->input["life"].is_number_integer()) {
            reactor_.finish(*request, error("invalid_request"));
            return;
        }
        const auto find_resident = [](const Json& state, const std::string& name) {
            for (const auto& resident : state.value("residents", Json::array()))
                if (resident.value("id", "") == name) return resident;
            return Json{};
        };
        auto snapshot = [this, request] {
            return quest_.life(*request->player, request->connection, request->id,
                               Json{{"verb", "look"}, {"life", request->input["life"]}}, nullptr, request->closed_ms);
        };
        enqueue(db_, request, [this, request, snapshot, npc, find_resident] {
            const auto player = *request->player;
            if (const auto prior = quest_.replay(player, request->id, "life_chat", request->input))
                return Json{{"previous", *prior}};
            auto before = snapshot();
            const auto life = request->input["life"].get<std::int64_t>();
            if (!before.value("ok", false) || before.at("life") != life) return error("stale_life");
            const auto scene = before.value("scene", "");
            const auto& config = quest_.world_config();
            const auto fallback_npc = config.default_npc_for_scene(scene);
            const auto selected = npc.value_or(fallback_npc.value_or(""));
            const auto* resident = config.find_life_resident(selected);
            if (resident == nullptr ||
                (selected == "sun" && before.value("rescue", "") != "saved")) {
                return error("life_action_unavailable");
            }
            const auto live = find_resident(before, selected);
            if (resident->movable ? live.is_null() : scene != resident->scene) {
                return error("life_action_unavailable");
            }
            const auto tile = live.is_null() ? resident->tile : live.value("tile", 0);
            if (npc && std::abs(before.value("tile", 0) - tile) > 1) return error("move_closer");
            auto context = quest_.life_dialogue_context(player, life, selected);
            context["npc"] = selected;
            context["scene"] = scene;
            std::string fact;
            if (selected == "merchant" && before.value("sold_herbs", false)) fact = "我见过这位客人售药。";
            if (selected == "merchant" && before.contains("sun_report")) fact += before.at("sun_report").get<std::string>();
            if (selected == "senior" && before.value("helped", 0) > 0) fact = "我记得你给我送过药。";
            if (selected == "disciple" && before.value("sword", 0) > 0) fact = "你已学会一式重阳剑法。";
            if (selected == "sun") fact = before.value("sun_greeting", "");
            if (selected == "keeper" && scene == "hidden_vale") fact = "蜂群新迁进石屋旁的树。小声些，别惊动它们。";
            if (selected == "keeper" && scene == "tomb") fact = "墓里人多，我出来走走。有什么话就在林边说吧。";
            if (selected == "guo" && scene == "city_wall") fact = "守军需要接应。先把伤者送到城墙内侧。";
            if (selected == "huang" && scene == "city_wall") fact = "城上缺物资。把送来的东西交到我手里，我会清点。";
            if (selected == "yelv") fact = before.at("siege").value("phase", "") == "attack" ?
                "我正接应城上换防的守军。你若来帮忙，先选一处城段。" : "我在城头巡视，留意城下的动静。";
            context["fact"] = std::move(fact);
            return context;
        }, [this, request, message, snapshot, find_resident](std::optional<Json> context, const char* failure) {
            if (!context || context->contains("error") || context->contains("previous")) {
                reactor_.finish(*request, !context ? error(failure) :
                    context->contains("previous") ? context->at("previous") : std::move(*context));
                return;
            }
            const auto scene = context->at("scene").get<std::string>();
            AgentTurn turn;
            turn.request_id = request->id;
            turn.npc = context->at("npc").get<std::string>();
            turn.message = *message;
            turn.quest_state = request->input.at("life") == 1 ? "少年杨过" : "当地孩童";
            const auto& fact = context->at("fact").get_ref<const std::string&>();
            if (context->contains("event")) turn.history.push_back("亲历事件：" + context->at("event").get<std::string>());
            if (!fact.empty()) turn.history.push_back("我亲历或获报的事：" + fact);
            const auto& history = context->at("history");
            const auto count = std::min<std::size_t>(history.size(), 3);
            for (auto i = history.size() - count; i < history.size(); ++i) {
                turn.history.push_back("玩家：" + history[i].value("user", ""));
                turn.history.push_back("NPC：" + history[i].value("assistant", ""));
            }
            const auto* resident_cfg = quest_.world_config().find_life_resident(turn.npc);
            const auto fallback = fact.empty() ? (resident_cfg ? resident_cfg->greeting : std::string{}) : fact;
            enqueue_rpc(request, turn,
                [this, request, snapshot, scene, fallback, npc = turn.npc, find_resident](std::optional<AgentDecision> decision, const char*) {
                    const bool used = decision && decision->kind == AgentDecision::Kind::reply;
                    const auto text = used ? decision->reply : fallback;
                    database(request, [this, request, snapshot, scene, text, used, npc, find_resident] {
                        const auto current = snapshot();
                        if (!current.value("ok", false) || current.at("life") != request->input["life"] ||
                            current.at("scene") != scene) {
                            return reply(error("stale_life"));
                        }
                        const auto* resident_info = quest_.world_config().find_life_resident(npc);
                        if (resident_info == nullptr) {
                            return reply(error("npc_unavailable"));
                        }
                        const bool targeted = request->input.contains("npc");
                        if (resident_info->movable) {
                            const auto resident = find_resident(current, npc);
                            if (resident.is_null() || (targeted &&
                                std::abs(current.value("tile", 0) - resident.value("tile", 0)) > 1)) {
                                return reply(error("npc_unavailable"));
                            }
                        } else if (targeted) {
                            if (scene != resident_info->scene ||
                                std::abs(current.value("tile", 0) - resident_info->tile) > 1) {
                                return reply(error("npc_unavailable"));
                            }
                        }
                        return reply(quest_.finish_life_chat(*request->player, request->id, request->input, npc,
                            Json{{"ok", true}, {"message", text}, {"degraded", !used}}, request->control.get()));
                    });
                });
        });
    }

    void handle(const RequestPtr& request) {
        if (request->op == "metrics") {
            if (!request->input.empty()) {
                reactor_.finish(*request, error("invalid_request"));
                return;
            }
            if (request->peer_ip != "127.0.0.1") {
                reactor_.finish(*request, error("forbidden"));
                return;
            }
            reactor_.finish(*request, Json{{"ok", true}, {"metrics", metrics_.snapshot()}});
            return;
        }
        if (request->op == "subscribe") {
            if (request->input.size() != 1 || !request->input.contains("events") ||
                !request->input["events"].is_boolean()) {
                reactor_.finish(*request, error("invalid_request"));
                return;
            }
            const bool enabled = request->input["events"].get<bool>();
            reactor_.set_subscribed(request->connection, enabled);
            reactor_.finish(*request, Json{{"ok", true}, {"subscribed", enabled}});
            return;
        }
        if (request->op == "ping") return probe(request);
        if (request->op == "guest") return open_session(request);
        if (!request->player) {
            reactor_.finish(*request, error("session_required"));
            return;
        }
        if (request->op == "life_chat") {
            life_chat(request);
            return;
        }
        if (request->op == "life_guide" && request->input.empty()) {
            database_read(request, [request](DbConnection& conn) {
                return reply(Quest::life_guide_on(conn, *request->player));
            });
            return;
        }
        if (request->op == "life") {
            database(request, [this, request] {
                std::vector<PeerPush> pushes;
                auto data = quest_.life(*request->player, request->connection, request->id,
                                        request->input, request->control.get(), request->closed_ms, &pushes);
                return Response{std::move(data), std::nullopt, std::move(pushes)};
            });
            return;
        }
        if (request->op == "chat") return start_chat(request);
        if (request->op == "status" && request->input.empty()) {
            if (trace_status_) {
                const auto queued = Clock::now();
                database_read(request, [request, queued](DbConnection& conn) {
                    const auto started = Clock::now();
                    auto result = Quest::state_on(conn, *request->player);
                    using Micros = std::chrono::duration<double, std::micro>;
                    result["timing_us"] = {{"db_queue", Micros(started - queued).count()},
                                           {"db_work", Micros(Clock::now() - started).count()}};
                    return reply(std::move(result));
                });
            } else {
                database_read(request, [request](DbConnection& conn) {
                    return reply(Quest::state_on(conn, *request->player));
                });
            }
        } else if (request->op == "growth" || request->op == "meditate" ||
                   request->op == "set_name" || request->op == "journey" ||
                   request->op == "pickup_sword" || request->op == "equip_sword" ||
                   request->op == "unequip_sword" || request->op == "study_manual" || request->op == "elixir" || request->op == "travel") {
            database(request, [this, request] {
                return reply(quest_.cultivate(*request->player, request->connection, request->id,
                                              request->op, request->input, request->control.get()));
            });
        } else if (request->op == "learn" || request->op == "practice" || request->op == "verify") {
            database(request, [this, request] {
                return reply(quest_.perform(*request->player, request->connection, request->id, request->op,
                                            request->input, request->control.get()));
            });
        } else {
            reactor_.finish(*request, error("invalid_request"));
        }
    }

    static constexpr std::size_t max_inflight_rpcs = 64;

    Quest quest_;
    ReadPool read_pool_;
    const std::chrono::milliseconds rpc_budget_;
    const bool trace_status_ = std::getenv("ZHONGNAN_TRACE_STATUS") != nullptr;
    std::set<ChatKey> active_chats_;
    std::size_t inflight_rpcs_ = 0;
    ServerMetrics metrics_;
    Reactor reactor_;
    WorkQueue db_{128, 1};
    WorkQueue db_read_{128, 2};
    AgentClient agent_;
};
}  // namespace
}  // namespace zhongnan

namespace {

#ifdef _WIN32
std::string utf8_argument(const wchar_t* input) {
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) throw std::runtime_error("invalid command-line argument");
    std::string result(static_cast<std::size_t>(size), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, -1, result.data(), size, nullptr, nullptr)) {
        throw std::runtime_error("could not encode command-line argument");
    }
    result.pop_back();
    return result;
}
#else
const char* utf8_argument(const char* input) { return input; }
#endif

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    if (argc != 4 && argc != 5) {
        std::cerr << "Usage: zhongnan_server GAME_PORT AGENT_PORT DB_PATH [WORLD_SEED]\n";
        return 2;
    }
    try {
        zhongnan::block_shutdown_signals();
        const auto port = zhongnan::parse_port(utf8_argument(argv[1]));
        const std::string database = utf8_argument(argv[3]);
        std::optional<std::uint32_t> seed;
        if (argc == 5) {
            const std::string text = utf8_argument(argv[4]);
            std::uint32_t value = 0;
            const auto end = text.data()+text.size();
            const auto result = std::from_chars(text.data(),end,value);
            if (result.ec != std::errc{} || result.ptr != end) throw std::runtime_error("invalid world seed");
            seed = value;
        }
        const char* listen = std::getenv("ZHONGNAN_LISTEN_IPV4");
        const std::string address = listen ? listen : "127.0.0.1";
        zhongnan::Backend backend(port, zhongnan::parse_port(utf8_argument(argv[2])), database.c_str(), seed, address);
        std::cout << "Game server on " << address << ':' << port << std::endl;
        backend.run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
