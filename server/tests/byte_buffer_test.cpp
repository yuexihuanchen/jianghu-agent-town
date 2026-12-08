#include "byte_buffer.hpp"

#ifdef ZHONGNAN_USE_GTEST_COMPAT
#include "gtest_compat.hpp"
#else
#include <gtest/gtest.h>
#endif

#include <limits>
#include <stdexcept>
#include <string>

namespace {

TEST(ByteBufferTest, InitialStateIsEmpty) {
    zhongnan::ByteBuffer buf;
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.readable_bytes(), 0u);
    EXPECT_EQ(buf.readable(), "");
}

TEST(ByteBufferTest, AppendAndConsumeFull) {
    zhongnan::ByteBuffer buf(16);
    buf.append("hello");
    EXPECT_FALSE(buf.empty());
    EXPECT_EQ(buf.readable_bytes(), 5u);
    EXPECT_EQ(buf.readable(), "hello");

    buf.append(", world!", 8);
    EXPECT_EQ(buf.readable_bytes(), 13u);
    EXPECT_EQ(buf.readable(), "hello, world!");

    buf.consume(5);
    EXPECT_EQ(buf.readable_bytes(), 8u);
    EXPECT_EQ(buf.readable(), ", world!");

    buf.consume(8);
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.readable_bytes(), 0u);
    EXPECT_EQ(buf.readable(), "");
}

TEST(ByteBufferTest, PartialConsumeAndCompact) {
    zhongnan::ByteBuffer buf(16);
    buf.append("0123456789ab");  // 12 bytes, write_idx_=12
    buf.consume(10);             // read_idx_=10, readable="ab", tail_free=4
    EXPECT_EQ(buf.readable(), "ab");

    // Appending 8 bytes needs compaction (tail_free=4 < 8, total free=14 >= 8).
    buf.append("CDEFGHIJ");
    EXPECT_EQ(buf.readable_bytes(), 10u);
    EXPECT_EQ(buf.readable(), "abCDEFGHIJ");

    // Consuming more than available resets cleanly without underflow.
    buf.consume(100);
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.readable_bytes(), 0u);
}

TEST(ByteBufferTest, ClearResetsBuffer) {
    zhongnan::ByteBuffer buf(32);
    buf.append("some data");
    EXPECT_FALSE(buf.empty());
    buf.clear();
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.readable_bytes(), 0u);
    buf.append("fresh");
    EXPECT_EQ(buf.readable(), "fresh");
}

TEST(ByteBufferTest, LargeMultiChunkAppendAndZeroInitialCapacity) {
    zhongnan::ByteBuffer buf(0);
    std::string expected;
    for (int i = 0; i < 200; ++i) {
        std::string chunk(500, static_cast<char>('a' + (i % 26)));
        buf.append(chunk);
        expected.append(chunk);
    }
    EXPECT_EQ(buf.readable_bytes(), expected.size());
    EXPECT_EQ(buf.readable(), expected);

    // Interleaved consume and append across many compactions/resizes.
    std::size_t offset = 0;
    for (int i = 0; i < 50; ++i) {
        buf.consume(1234);
        offset += 1234;
        std::string extra(777, static_cast<char>('A' + (i % 26)));
        buf.append(extra);
        expected.append(extra);
        EXPECT_EQ(buf.readable(), std::string_view(expected).substr(offset));
    }
}

TEST(ByteBufferTest, AppendOverflowThrowsLengthError) {
    zhongnan::ByteBuffer buf(16);
    buf.append("a");
    EXPECT_THROW(buf.append(nullptr, std::numeric_limits<std::size_t>::max()), std::length_error);
    EXPECT_EQ(buf.readable(), "a");
}

}  // namespace
