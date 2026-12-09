#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace zhongnan {

inline constexpr std::uint64_t listener_key = 1;
inline constexpr std::uint64_t wakeup_key = 2;
inline constexpr std::uint64_t shutdown_key = 3;
inline constexpr int event_batch_size = 64;

struct ReadyEvent {
    std::uint64_t key;
    bool readable;
    bool writable;
    bool peer_closed;
    bool error;
};

// Owns descriptors and maps platform readiness to the shared reactor.
class ReactorPlatform {
public:
    virtual ~ReactorPlatform() = default;
    virtual int wait(ReadyEvent* events, std::chrono::milliseconds timeout) = 0;
    virtual bool accept(std::uint64_t key, bool keep, std::string* peer_ip = nullptr) = 0;
    virtual void close(std::uint64_t key) = 0;
    virtual void stop_listening() = 0;
    virtual void want_write(std::uint64_t key, bool enabled) = 0;
    virtual void stop_reading(std::uint64_t key) = 0;
    // Positive: transferred bytes. Zero: retry on readiness. -1: peer EOF. -2: socket error.
    virtual std::ptrdiff_t receive(std::uint64_t key, char* buffer, std::size_t size) = 0;
    // Positive: transferred bytes. Zero: retry on readiness. Negative: socket error.
    virtual std::ptrdiff_t send(std::uint64_t key, const char* buffer, std::size_t size) = 0;
    // May be called by worker threads.
    virtual void wake() = 0;
};

std::unique_ptr<ReactorPlatform> make_reactor_platform(std::uint16_t port, const std::string& address);

}  // namespace zhongnan
