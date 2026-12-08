#include "byte_buffer.hpp"

#include <cstring>
#include <limits>
#include <stdexcept>

namespace zhongnan {

ByteBuffer::ByteBuffer(std::size_t initial_capacity) : buffer_(initial_capacity) {}

void ByteBuffer::append(const char* data, std::size_t len) {
    if (len == 0) return;
    if (buffer_.size() - write_idx_ < len) {
        const std::size_t readable = write_idx_ - read_idx_;
        if (read_idx_ > 0) {
            if (readable > 0) {
                std::memmove(buffer_.data(), buffer_.data() + read_idx_, readable);
            }
            read_idx_ = 0;
            write_idx_ = readable;
        }
        if (buffer_.size() - write_idx_ < len) {
            if (len > std::numeric_limits<std::size_t>::max() - write_idx_) {
                throw std::length_error("ByteBuffer overflow");
            }
            const std::size_t required = write_idx_ + len;
            std::size_t next_size = buffer_.empty() ? 4096 : buffer_.size();
            while (next_size < required) {
                if (next_size > std::numeric_limits<std::size_t>::max() / 2) {
                    next_size = required;
                    break;
                }
                next_size *= 2;
            }
            buffer_.resize(next_size);
        }
    }
    std::memcpy(buffer_.data() + write_idx_, data, len);
    write_idx_ += len;
}

void ByteBuffer::append(std::string_view data) {
    append(data.data(), data.size());
}

std::string_view ByteBuffer::readable() const noexcept {
    if (read_idx_ == write_idx_) return {};
    return {buffer_.data() + read_idx_, write_idx_ - read_idx_};
}

std::size_t ByteBuffer::readable_bytes() const noexcept {
    return write_idx_ - read_idx_;
}

bool ByteBuffer::empty() const noexcept {
    return read_idx_ == write_idx_;
}

void ByteBuffer::consume(std::size_t n) noexcept {
    const std::size_t available = write_idx_ - read_idx_;
    if (n >= available) {
        read_idx_ = 0;
        write_idx_ = 0;
    } else {
        read_idx_ += n;
    }
}

void ByteBuffer::clear() noexcept {
    read_idx_ = 0;
    write_idx_ = 0;
}

}  // namespace zhongnan
