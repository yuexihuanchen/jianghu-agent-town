#pragma once

#include <chrono>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <ostream>
#include <string>
#include <string_view>

namespace zhongnan {

// Thread-safe structured single-line logger.
// Record format: [ts_ms][LEVEL][tag][req=<id>] <message>\n
class Logger {
public:
    enum class Level {
        info,
        warn,
        error,
    };

    static constexpr const char* level_name(Level level) noexcept {
        switch (level) {
            case Level::info: return "INFO";
            case Level::warn: return "WARN";
            case Level::error: return "ERROR";
        }
        return "INFO";
    }

    static std::string format_line(std::int64_t ts_ms,
                                   std::string_view level,
                                   std::string_view tag,
                                   std::string_view req_id,
                                   std::string_view message) {
        const auto append_sanitized = [](std::string& out, std::string_view text) {
            for (char ch : text) {
                out.push_back((ch == '\r' || ch == '\n') ? ' ' : ch);
            }
        };
        std::string line;
        line.reserve(48 + level.size() + tag.size() + req_id.size() + message.size());
        line.push_back('[');
        line.append(std::to_string(ts_ms));
        line.append("][");
        append_sanitized(line, level);
        line.append("][");
        append_sanitized(line, tag);
        line.append("][req=");
        append_sanitized(line, req_id);
        line.append("] ");
        append_sanitized(line, message);
        line.push_back('\n');
        return line;
    }

    static std::string format_line(std::int64_t ts_ms,
                                   Level level,
                                   std::string_view tag,
                                   std::string_view req_id,
                                   std::string_view message) {
        return format_line(ts_ms, level_name(level), tag, req_id, message);
    }

    static void set_stream(std::ostream* stream) {
        std::lock_guard<std::mutex> lock(mutex());
        default_stream() = stream ? stream : &std::cerr;
    }

    static void log(Level level,
                    std::string_view tag,
                    std::string_view req_id,
                    std::string_view message,
                    std::ostream* out = nullptr) {
        const auto ts_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::system_clock::now().time_since_epoch())
                               .count();
        const std::string line = format_line(ts_ms, level_name(level), tag, req_id, message);
        std::lock_guard<std::mutex> lock(mutex());
        std::ostream* target = out ? out : default_stream();
        if (target) {
            (*target) << line;
            target->flush();
        }
    }

    static void info(std::string_view tag, std::string_view req_id, std::string_view msg,
                     std::ostream* out = nullptr) {
        log(Level::info, tag, req_id, msg, out);
    }

    static void warn(std::string_view tag, std::string_view req_id, std::string_view msg,
                     std::ostream* out = nullptr) {
        log(Level::warn, tag, req_id, msg, out);
    }

    static void error(std::string_view tag, std::string_view req_id, std::string_view msg,
                      std::ostream* out = nullptr) {
        log(Level::error, tag, req_id, msg, out);
    }

private:
    static std::mutex& mutex() {
        static std::mutex mu;
        return mu;
    }

    static std::ostream*& default_stream() {
        static std::ostream* stream = &std::cerr;
        return stream;
    }
};

}  // namespace zhongnan
