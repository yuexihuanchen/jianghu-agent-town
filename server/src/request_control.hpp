#pragma once

#include <chrono>
#include <functional>
#include <mutex>
#include <utility>

namespace zhongnan {

using Clock = std::chrono::steady_clock;

// The database takes this gate immediately before starting a mutation.
class RequestControl {
public:
    explicit RequestControl(Clock::time_point deadline) : deadline_(deadline) {}
    Clock::time_point deadline() const { return deadline_; }

    bool expired() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return cancelled_ || Clock::now() >= deadline_;
    }

    bool begin_commit() {
        std::function<void()> stale;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (cancelled_ || Clock::now() >= deadline_) return false;
            committing_ = true;
            stale = std::move(on_cancel_);
        }
        return true;
    }

    void on_cancel(std::function<void()> callback) {
        bool invoke_now = false;
        std::function<void()> stale;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (cancelled_ || (!committing_ && Clock::now() >= deadline_)) {
                cancelled_ = true;
                stale = std::move(on_cancel_);
                invoke_now = true;
            } else if (!committing_) {
                stale = std::move(on_cancel_);
                on_cancel_ = std::move(callback);
            }
        }
        if (invoke_now && callback) callback();
    }

    void cancel() {
        std::function<void()> callback;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!committing_ && !cancelled_) {
                cancelled_ = true;
                callback = std::move(on_cancel_);
            }
        }
        if (callback) callback();
    }

private:
    const Clock::time_point deadline_;
    mutable std::mutex mutex_;
    bool cancelled_ = false;
    bool committing_ = false;
    std::function<void()> on_cancel_;
};

}  // namespace zhongnan
