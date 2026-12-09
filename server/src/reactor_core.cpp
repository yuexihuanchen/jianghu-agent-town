#include "reactor.hpp"

#include "byte_buffer.hpp"
#include "reactor_platform.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <set>
#include <string_view>
#include <utility>

namespace zhongnan {
namespace {
using namespace std::chrono_literals;
constexpr std::size_t max_frame = 64 * 1024;
constexpr std::size_t max_output = 128 * 1024;
constexpr std::size_t max_connections = 512;
constexpr std::size_t default_max_per_ip_remote = 64;
constexpr std::size_t default_max_per_ip_loopback = 512;
constexpr std::size_t max_in_flight = 16;
constexpr std::size_t max_jobs = 256;
constexpr auto idle_timeout = 30s;
constexpr auto request_timeout = 3s;

std::size_t resolve_per_ip_limit(std::size_t explicit_limit) {
    if (explicit_limit > 0) return explicit_limit;
    const char* env = std::getenv("ZHONGNAN_MAX_CONN_PER_IP");
    if (env == nullptr || env[0] == '\0') return 0;
    const std::string_view text(env);
    std::size_t parsed = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (ec == std::errc{} && ptr == text.data() + text.size() && parsed > 0) {
        return parsed;
    }
    return 0;
}
std::string encode_frame(const Json& message) {
    const auto payload = message.dump(-1, ' ', false, Json::error_handler_t::replace);
    const auto size = static_cast<std::uint32_t>(payload.size());
    std::string frame;
    frame.reserve(4 + size);
    for (int shift : {24, 16, 8, 0}) {
        frame.push_back(static_cast<char>((size >> shift) & 0xff));
    }
    frame.append(payload);
    return frame;
}

Json decode_frame(const char* input, std::size_t size) {
    // Cap nesting before constructing deeply recursive objects.
    struct TooDeep {};
    try {
        return Json::parse(input, input + size, [](int depth, auto, auto&) {
            if (depth > 12) throw TooDeep{};
            return true;
        }, false);
    } catch (const TooDeep&) {
        return Json(nullptr);
    }
}
}  // namespace

Json error(std::string code) { return {{"ok", false}, {"error", std::move(code)}}; }
Json success() { return {{"ok", true}}; }

struct Reactor::Impl {
    struct Connection {
        std::shared_ptr<std::atomic<std::int64_t>> closed_ms = std::make_shared<std::atomic<std::int64_t>>(0);
        ByteBuffer input;
        ByteBuffer output;
        std::optional<std::int64_t> player;
        std::string peer_ip;
        bool subscribed = false;
        bool opening_session = false;
        bool peer_eof = false;
        std::unordered_map<std::string, std::shared_ptr<const Request>> pending;
        Clock::time_point idle = Clock::now() + idle_timeout;
        Clock::time_point alarm{};
    };

    Impl(std::uint16_t port, std::chrono::milliseconds chat_timeout, RequestHandler handler,
         const std::string& address, std::size_t max_per_ip, ServerMetrics* metrics_ptr)
        : io(make_reactor_platform(port, address)), handler(std::move(handler)),
          chat_timeout(chat_timeout), configured_max_per_ip(resolve_per_ip_limit(max_per_ip)),
          metrics(metrics_ptr) {}

    std::size_t effective_limit(const std::string& peer_ip) const {
        if (configured_max_per_ip > 0) return configured_max_per_ip;
        return peer_ip == "127.0.0.1" ? default_max_per_ip_loopback : default_max_per_ip_remote;
    }

    void arm(std::uint64_t key, Connection& connection) {
        timers.erase({connection.alarm, key});
        connection.alarm = connection.idle;
        for (const auto& entry : connection.pending) {
            connection.alarm = std::min(connection.alarm, entry.second->control->deadline());
        }
        timers.emplace(connection.alarm, key);
    }

    void disconnect(std::uint64_t key) {
        auto found = connections.find(key);
        if (found == connections.end()) return;
        auto& connection = found->second;
        connection.closed_ms->store(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
        for (const auto& entry : connection.pending) entry.second->control->cancel();
        timers.erase({connection.alarm, key});
        const auto ip_it = ip_counts_.find(connection.peer_ip);
        if (ip_it != ip_counts_.end()) {
            if (ip_it->second <= 1) {
                ip_counts_.erase(ip_it);
            } else {
                --ip_it->second;
            }
        }
        if (metrics != nullptr) {
            metrics->active_connections.fetch_sub(1, std::memory_order_relaxed);
        }
        io->close(key);
        connections.erase(found);
    }

    void send_response(std::uint64_t key, Json reply) {
        auto found = connections.find(key);
        if (found == connections.end()) return;
        auto& connection = found->second;
        auto frame = encode_frame(reply);
        if (frame.size() > max_frame + 4 || frame.size() + connection.output.readable_bytes() > max_output) {
            disconnect(key);
            return;
        }
        const bool was_empty = connection.output.empty();
        connection.output.append(frame);
        if (was_empty) {
            io->want_write(key, true);
        }
    }

    void accept_ready() {
        for (unsigned i = 0; i < 32; ++i) {
            const auto key = next_connection++;
            const bool keep = connections.size() < max_connections;
            std::string peer_ip;
            if (!io->accept(key, keep, &peer_ip)) return;
            if (!keep) continue;
            const auto ip_it = ip_counts_.find(peer_ip);
            const std::size_t current = ip_it == ip_counts_.end() ? 0u : ip_it->second;
            if (current >= effective_limit(peer_ip)) {
                io->close(key);
                if (metrics != nullptr) {
                    metrics->rejected_per_ip.fetch_add(1, std::memory_order_relaxed);
                }
                continue;
            }
            auto [entry, inserted] = connections.try_emplace(key);
            if (inserted) {
                entry->second.peer_ip = peer_ip;
                ++ip_counts_[peer_ip];
                if (metrics != nullptr) {
                    metrics->total_connections.fetch_add(1, std::memory_order_relaxed);
                    metrics->active_connections.fetch_add(1, std::memory_order_relaxed);
                }
                arm(key, entry->second);
            }
        }
    }

    void dispatch(std::uint64_t key, Json message) {
        if (!message.is_object() || !message.contains("id") || !message["id"].is_string() ||
            !message.contains("op") || !message["op"].is_string()) {
            if (metrics != nullptr) {
                metrics->requests_total.fetch_add(1, std::memory_order_relaxed);
                metrics->requests_error.fetch_add(1, std::memory_order_relaxed);
            }
            send_response(key, error("invalid_request"));
            return;
        }
        auto id = message["id"].get<std::string>();
        auto op = message["op"].get<std::string>();
        if (id.empty() || id.size() > 64 || id.find('\0') != std::string::npos) {
            if (metrics != nullptr) {
                metrics->requests_total.fetch_add(1, std::memory_order_relaxed);
                metrics->requests_error.fetch_add(1, std::memory_order_relaxed);
            }
            send_response(key, error("invalid_request"));
            return;
        }
        auto& connection = connections.at(key);
        if (connection.pending.count(id) != 0) {
            // The original request owns this correlation ID until completion.
            return;
        }
        if (connection.pending.size() >= max_in_flight || connection.opening_session || stopping) {
            if (metrics != nullptr) {
                metrics->requests_total.fetch_add(1, std::memory_order_relaxed);
                metrics->requests_error.fetch_add(1, std::memory_order_relaxed);
                metrics->busy_rejections.fetch_add(1, std::memory_order_relaxed);
            }
            auto response = error("busy");
            response["id"] = id;
            send_response(key, std::move(response));
            return;
        }
        if (metrics != nullptr) {
            metrics->requests_total.fetch_add(1, std::memory_order_relaxed);
        }
        const auto budget = (op == "chat" || op == "life_chat") ? chat_timeout : request_timeout;
        message.erase("id");
        message.erase("op");
        auto request = std::make_shared<const Request>(Request{
            key, std::move(id), std::move(op), connection.player,
            std::move(message), connection.closed_ms, std::make_shared<RequestControl>(Clock::now() + budget),
            connection.peer_ip});
        connection.pending.emplace(request->id, request);
        connection.opening_session = request->op == "guest";
        arm(key, connection);
        handler(std::move(request));
    }

    bool read_ready(std::uint64_t key) {
        std::array<char, 8192> buffer{};
        for (int iter = 0; iter < 16; ++iter) {
            auto found = connections.find(key);
            if (found == connections.end()) return true;
            auto& connection = found->second;
            const auto count = io->receive(key, buffer.data(), buffer.size());
            if (count == -2) {
                disconnect(key);
                return true;
            }
            if (count == -1) {
                connection.peer_eof = true;
                io->stop_reading(key);
                return true;
            }
            if (count == 0) return true;
            connection.idle = Clock::now() + idle_timeout;
            connection.input.append(buffer.data(), static_cast<std::size_t>(count));
            while (connection.input.readable_bytes() >= 4) {
                const auto view = connection.input.readable();
                std::uint32_t size = 0;
                for (std::size_t i = 0; i < 4; ++i) {
                    size = (size << 8) | static_cast<unsigned char>(view[i]);
                }
                if (size == 0 || size > max_frame) {
                    disconnect(key);
                    return true;
                }
                if (view.size() < 4 + size) break;
                auto message = decode_frame(view.data() + 4, size);
                connection.input.consume(4 + size);
                dispatch(key, std::move(message));
                if (!connections.count(key)) return true;
            }
            arm(key, connection);
        }
        return false;
    }

    void write_ready(std::uint64_t key) {
        auto& connection = connections.at(key);
        const auto data = connection.output.readable();
        if (data.empty()) return;
        const auto count = io->send(key, data.data(), data.size());
        if (count > 0) {
            connection.output.consume(static_cast<std::size_t>(count));
            if (connection.output.empty()) {
                io->want_write(key, false);
                if (connection.peer_eof) {
                    disconnect(key);
                }
            }
        } else if (count < 0) {
            disconnect(key);
        }
    }

    bool pending(const Request& request) const {
        const auto connection = connections.find(request.connection);
        if (connection == connections.end()) return false;
        const auto entry = connection->second.pending.find(request.id);
        return entry != connection->second.pending.end() && entry->second->control == request.control;
    }

    void finish(const Request& request, Json response, std::optional<std::int64_t> bind) {
        if (!pending(request)) return;
        auto& connection = connections.at(request.connection);
        connection.pending.erase(request.id);
        if (request.op == "guest") {
            connection.opening_session = false;
            if (bind && !request.control->expired()) connection.player = bind;
        }
        if (request.control->expired()) response = error("request_timeout");
        if (metrics != nullptr) {
            if (response.value("ok", false)) {
                metrics->requests_ok.fetch_add(1, std::memory_order_relaxed);
            } else {
                metrics->requests_error.fetch_add(1, std::memory_order_relaxed);
            }
        }
        arm(request.connection, connection);
        response["id"] = request.id;
        send_response(request.connection, std::move(response));
    }

    bool push_event(std::uint64_t key, Json event_frame) {
        auto found = connections.find(key);
        if (found == connections.end()) return false;
        auto& connection = found->second;
        if (connection.peer_eof) return false;
        auto frame = encode_frame(event_frame);
        if (frame.size() > max_frame + 4 || frame.size() + connection.output.readable_bytes() > max_output) {
            return false;
        }
        const bool was_empty = connection.output.empty();
        connection.output.append(frame);
        if (was_empty) {
            io->want_write(key, true);
        }
        return true;
    }

    void set_subscribed(std::uint64_t key, bool enabled) {
        auto found = connections.find(key);
        if (found != connections.end()) {
            found->second.subscribed = enabled;
        }
    }

    bool is_subscribed(std::uint64_t key) const {
        const auto found = connections.find(key);
        return found != connections.end() && !found->second.peer_eof && found->second.subscribed;
    }

    void expire() {
        const auto now = Clock::now();
        while (!timers.empty() && timers.begin()->first <= now) {
            const auto key = timers.begin()->second;
            auto& connection = connections.at(key);
            if (connection.idle <= now) {
                disconnect(key);
                continue;
            }
            std::vector<std::shared_ptr<const Request>> expired;
            for (const auto& entry : connection.pending) {
                if (entry.second->control->deadline() <= now) expired.push_back(entry.second);
            }
            for (const auto& request : expired) {
                request->control->cancel();
                finish(*request, error("request_timeout"), {});
            }
        }
    }

    void post(Task task) {
        {
            std::lock_guard<std::mutex> lock(completions_lock);
            completions.push_back(std::move(task));
        }
        io->wake();
    }

    void drain() {
        std::deque<Task> ready;
        {
            std::lock_guard<std::mutex> lock(completions_lock);
            ready.swap(completions);
        }
        for (auto& completion : ready) completion();
    }

    void run() {
        std::array<ReadyEvent, event_batch_size> events{};
        while (true) {
            expire();
            if (stopping && (jobs == 0 || Clock::now() >= shutdown_deadline)) {
                const bool buffered = std::any_of(connections.begin(), connections.end(),
                    [](const auto& entry) { return !entry.second.output.empty(); });
                if (!buffered || Clock::now() >= shutdown_deadline) break;
            }
            auto deadline = stopping ? shutdown_deadline : Clock::now() + 1s;
            if (!timers.empty()) deadline = std::min(deadline, timers.begin()->first);
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
            const int count = io->wait(events.data(), std::max(0ms, remaining));
            for (int i = 0; i < count; ++i) {
                const auto& event = events[static_cast<std::size_t>(i)];
                if (event.key == listener_key) {
                    if (!stopping) accept_ready();
                } else if (event.key == wakeup_key) {
                    drain();
                } else if (event.key == shutdown_key) {
                    if (!stopping) {
                        stopping = true;
                        io->stop_listening();
                        shutdown_deadline = Clock::now() + std::max(chat_timeout, 3000ms) + 1s;
                    }
                } else if (connections.count(event.key)) {
                    if (event.error) {
                        disconnect(event.key);
                        continue;
                    }
                    bool drained = true;
                    if (event.readable) drained = read_ready(event.key);
                    if (event.writable && connections.count(event.key)) write_ready(event.key);
                    if (connections.count(event.key)) {
                        auto& connection = connections.at(event.key);
                        if (event.peer_closed && (!event.readable || drained) && !connection.peer_eof) {
                            connection.peer_eof = true;
                            io->stop_reading(event.key);
                        }
                        if (connection.peer_eof && connection.output.empty()) {
                            disconnect(event.key);
                        }
                    }
                }
            }
        }
    }

    std::unique_ptr<ReactorPlatform> io;
    bool stopping = false;
    RequestHandler handler;
    const std::chrono::milliseconds chat_timeout;
    const std::size_t configured_max_per_ip = 0;
    ServerMetrics* metrics = nullptr;
    std::uint64_t next_connection = 4;
    std::unordered_map<std::uint64_t, Connection> connections;
    std::unordered_map<std::string, std::size_t> ip_counts_;
    std::set<std::pair<Clock::time_point, std::uint64_t>> timers;
    std::size_t jobs = 0;
    Clock::time_point shutdown_deadline{};
    std::mutex completions_lock;
    std::deque<Task> completions;
};

Reactor::Reactor(std::uint16_t port, std::chrono::milliseconds chat_timeout, RequestHandler handler,
                 const std::string& address, std::size_t max_per_ip, ServerMetrics* metrics)
    : impl_(std::make_unique<Impl>(port, chat_timeout, std::move(handler), address, max_per_ip, metrics)) {}
Reactor::~Reactor() {
    while (!impl_->connections.empty()) impl_->disconnect(impl_->connections.begin()->first);
}

void Reactor::run() {
    auto close_all = [this] {
        while (!impl_->connections.empty()) impl_->disconnect(impl_->connections.begin()->first);
    };
    try {
        impl_->run();
    } catch (...) {
        close_all();
        throw;
    }
    close_all();
}

void Reactor::stop() {
    impl_->post([impl = impl_.get()] {
        if (!impl->stopping) {
            impl->stopping = true;
            impl->io->stop_listening();
            impl->shutdown_deadline = Clock::now() + std::max(impl->chat_timeout, 3000ms) + 1s;
        }
    });
}

bool Reactor::reserve_job() {
    if (impl_->jobs >= max_jobs) return false;
    ++impl_->jobs;
    return true;
}

void Reactor::release_job() { --impl_->jobs; }
void Reactor::post(Task completion) { impl_->post(std::move(completion)); }
bool Reactor::is_pending(const Request& request) const { return impl_->pending(request); }

void Reactor::finish(const Request& request, Json reply, std::optional<std::int64_t> bind) {
    impl_->finish(request, std::move(reply), bind);
}

bool Reactor::push_event(std::uint64_t connection_key, Json event_frame) {
    return impl_->push_event(connection_key, std::move(event_frame));
}

void Reactor::set_subscribed(std::uint64_t connection_key, bool enabled) {
    impl_->set_subscribed(connection_key, enabled);
}

bool Reactor::is_subscribed(std::uint64_t connection_key) const {
    return impl_->is_subscribed(connection_key);
}

}  // namespace zhongnan
