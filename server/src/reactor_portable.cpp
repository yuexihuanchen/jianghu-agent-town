#include "reactor_platform.hpp"

#include <utility>

#include <boost/asio.hpp>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <deque>
#include <optional>
#include <unordered_map>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace zhongnan {
namespace {
namespace asio = boost::asio;
using Tcp = asio::ip::tcp;
using ErrorCode = boost::system::error_code;

bool retryable(const ErrorCode& error) {
    return error == asio::error::would_block || error == asio::error::try_again ||
           error == asio::error::interrupted;
}

bool fd_exhausted(const ErrorCode& error) {
    if (error == asio::error::no_descriptors) return true;
#ifndef _WIN32
    if (error.value() == EMFILE || error.value() == ENFILE) return true;
#endif
    return false;
}

class PortablePlatform final : public ReactorPlatform {
public:
    PortablePlatform(std::uint16_t port, const std::string& address)
        : listener_(context_), signals_(context_, SIGINT, SIGTERM) {
#if defined(_WIN32) && defined(SIGBREAK)
        signals_.add(SIGBREAK);
#endif
#ifndef _WIN32
        idle_fd_ = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
#endif
        listener_.open(Tcp::v4());
#ifndef _WIN32
        listener_.set_option(asio::socket_base::reuse_address(true));
#endif
        listener_.bind(Tcp::endpoint(asio::ip::make_address_v4(address), port));
        listener_.listen(128);
#ifndef _WIN32
        listener_.non_blocking(true);
#endif
        arm_listener();
        signals_.async_wait([this](const ErrorCode& error, int) {
            if (!error) ready_.push_back({shutdown_key, false, false, false, false});
        });
    }

    ~PortablePlatform() override {
#ifndef _WIN32
        if (idle_fd_ >= 0) ::close(idle_fd_);
#endif
    }

    int wait(ReadyEvent* events, std::chrono::milliseconds timeout) override {
        context_.restart();
        if (ready_.empty()) {
            if (timeout.count() > 0) context_.run_one_for(timeout);
            else context_.poll_one();
        }
        int count = 0;
        while (count < event_batch_size) {
            if (ready_.empty() && context_.poll_one() == 0) break;
            if (ready_.empty()) continue;
            events[count++] = ready_.front();
            ready_.pop_front();
        }
        return count;
    }

    bool accept(std::uint64_t key, bool keep, std::string* peer_ip = nullptr) override {
        if (accept_error_) throw boost::system::system_error(accept_error_, "accept");
#ifdef _WIN32
        if (!accepted_) return false;
        Tcp::socket socket = std::move(*accepted_);
        accepted_.reset();
#else
        Tcp::socket socket(context_);
        ErrorCode error;
        listener_.accept(socket, error);
        if (error) {
            if (retryable(error) || error == asio::error::connection_aborted) {
                arm_listener();
                return false;
            }
            if (fd_exhausted(error)) {
                if (idle_fd_ >= 0) {
                    ::close(idle_fd_);
                    idle_fd_ = -1;
                    const int dropped = ::accept(listener_.native_handle(), nullptr, nullptr);
                    if (dropped >= 0) ::close(dropped);
                    idle_fd_ = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
                    arm_listener();
                    return false;
                }
                listener_paused_ = true;
                return false;
            }
            throw boost::system::system_error(error, "accept");
        }
#endif
        if (peer_ip != nullptr) {
            ErrorCode ec;
            const auto ep = socket.remote_endpoint(ec);
            if (!ec) {
                *peer_ip = ep.address().to_string();
            } else {
                peer_ip->clear();
            }
        }
        if (keep) {
            socket.non_blocking(true);
            auto [it, inserted] = clients_.try_emplace(key, std::move(socket));
            if (inserted) arm_read(key, it->second);
        }
        arm_listener();
        return true;
    }

    void close(std::uint64_t key) override {
        auto client = clients_.find(key);
        if (client == clients_.end()) return;
        ErrorCode ignored;
        // Finish the send half before releasing a socket with an outstanding read wait.
        client->second.socket.shutdown(Tcp::socket::shutdown_send, ignored);
        clients_.erase(client);
#ifndef _WIN32
        if (idle_fd_ < 0) idle_fd_ = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
#endif
        if (listener_paused_ && listener_.is_open()) {
            listener_paused_ = false;
            arm_listener();
        }
    }

    void stop_listening() override {
        listener_paused_ = false;
        accept_pending_ = false;
        listener_.close();
#ifdef _WIN32
        accepted_.reset();
#endif
    }

    void want_write(std::uint64_t key, bool enabled) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return;
        found->second.write_enabled = enabled;
        arm_write(key, found->second);
    }

    void stop_reading(std::uint64_t key) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return;
        found->second.read_enabled = false;
    }

    std::ptrdiff_t receive(std::uint64_t key, char* data, std::size_t size) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return -2;
        ErrorCode error;
        const auto n = found->second.socket.read_some(asio::buffer(data, size), error);
        if (n > 0) {
            arm_read(key, found->second);
            return static_cast<std::ptrdiff_t>(n);
        }
        if (error == asio::error::eof) {
            found->second.read_enabled = false;
            return -1;
        }
        if (!error || retryable(error)) {
            arm_read(key, found->second);
            return 0;
        }
        return -2;
    }

    std::ptrdiff_t send(std::uint64_t key, const char* data, std::size_t size) override {
        auto found = clients_.find(key);
        if (found == clients_.end()) return -1;
        ErrorCode error;
        const auto n = found->second.socket.write_some(asio::buffer(data, size), error);
        if (error && !retryable(error)) return -1;
        arm_write(key, found->second);
        return static_cast<std::ptrdiff_t>(n);
    }

    void wake() override {
        if (wake_posted_.exchange(true)) return;
        asio::post(context_, [this] {
            wake_posted_.store(false);
            ready_.push_back({wakeup_key, false, false, false, false});
        });
    }

private:
    struct Client {
        explicit Client(Tcp::socket socket) : socket(std::move(socket)) {}
        Tcp::socket socket;
        bool read_enabled = true;
        bool read_pending = false;
        bool write_enabled = false;
        bool write_pending = false;
    };

    void arm_listener() {
        if (!listener_.is_open() || accept_pending_) return;
        accept_pending_ = true;
#ifdef _WIN32
        listener_.async_accept([this](const ErrorCode& error, Tcp::socket socket) {
            accept_pending_ = false;
            if (!listener_.is_open()) return;
            if (error == asio::error::connection_aborted) {
                arm_listener();
                return;
            }
            if (fd_exhausted(error)) {
                listener_paused_ = true;
                return;
            }
            accept_error_ = error;
            if (!error) accepted_.emplace(std::move(socket));
            ready_.push_back({listener_key, true, false, false, false});
        });
#else
        listener_.async_wait(Tcp::acceptor::wait_read, [this](const ErrorCode& error) {
            accept_pending_ = false;
            if (!listener_.is_open()) return;
            if (error == asio::error::operation_aborted) return;
            if (error) accept_error_ = error;
            ready_.push_back({listener_key, true, false, false, false});
        });
#endif
    }

    void arm_read(std::uint64_t key, Client& client) {
        if (!client.read_enabled || client.read_pending) return;
        client.read_pending = true;
        client.socket.async_wait(Tcp::socket::wait_read, [this, key](const ErrorCode& error) {
            auto found = clients_.find(key);
            if (found == clients_.end()) return;
            found->second.read_pending = false;
            if (!found->second.read_enabled) return;
            if (error == asio::error::eof) {
                ready_.push_back({key, false, false, true, false});
            } else if (error) {
                ready_.push_back({key, false, false, false, true});
            } else {
                ready_.push_back({key, true, false, false, false});
            }
        });
    }

    void arm_write(std::uint64_t key, Client& client) {
        if (!client.write_enabled || client.write_pending) return;
        client.write_pending = true;
        client.socket.async_wait(Tcp::socket::wait_write, [this, key](const ErrorCode& error) {
            auto found = clients_.find(key);
            if (found == clients_.end()) return;
            found->second.write_pending = false;
            if (found->second.write_enabled) {
                ready_.push_back({key, false, !error, false, bool(error)});
            }
        });
    }

    asio::io_context context_;
    Tcp::acceptor listener_;
    asio::signal_set signals_;
    std::unordered_map<std::uint64_t, Client> clients_;
    std::deque<ReadyEvent> ready_;
    std::atomic<bool> wake_posted_{false};
    ErrorCode accept_error_;
    bool accept_pending_ = false;
    bool listener_paused_ = false;
#ifdef _WIN32
    std::optional<Tcp::socket> accepted_;
#else
    int idle_fd_ = -1;
#endif
};

}  // namespace

void block_shutdown_signals() {
    // The portable backend installs its signal handlers via Asio.
}

std::unique_ptr<ReactorPlatform> make_reactor_platform(std::uint16_t port, const std::string& address) {
    return std::make_unique<PortablePlatform>(port, address);
}

}  // namespace zhongnan
