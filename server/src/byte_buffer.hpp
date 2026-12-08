#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace zhongnan {

class ByteBuffer {
public:
    explicit ByteBuffer(std::size_t initial_capacity = 4096);

    void append(const char* data, std::size_t len);
    void append(std::string_view data);
    std::string_view readable() const noexcept;
    std::size_t readable_bytes() const noexcept;
    bool empty() const noexcept;
    void consume(std::size_t n) noexcept;
    void clear() noexcept;

private:
    std::vector<char> buffer_;
    std::size_t read_idx_ = 0;
    std::size_t write_idx_ = 0;
};

}  // namespace zhongnan
