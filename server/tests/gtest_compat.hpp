#pragma once

#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace zhongnan_gtest_compat {

struct FatalAssertionFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct TestCase {
    std::string suite;
    std::string name;
    std::function<void()> body;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& current_failures() {
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* suite, const char* name, std::function<void()> body) {
        registry().push_back(TestCase{suite, name, std::move(body)});
    }
};

inline void record_failure(const char* file, int line, const std::string& message, bool fatal) {
    ++current_failures();
    std::cerr << file << ':' << line << ": Failure: " << message << '\n';
    if (fatal) {
        throw FatalAssertionFailure(message);
    }
}

template <class Lhs, class Rhs>
std::string format_comparison(const char* lhs_expr, const char* op, const char* rhs_expr,
                              const Lhs& lhs, const Rhs& rhs) {
    std::ostringstream out;
    out << "Expected (" << lhs_expr << ") " << op << " (" << rhs_expr << "), actual: " << lhs << " vs " << rhs;
    return out.str();
}

}  // namespace zhongnan_gtest_compat

#define ZHONGNAN_GTEST_CONCAT_IMPL(a, b) a##b
#define ZHONGNAN_GTEST_CONCAT(a, b) ZHONGNAN_GTEST_CONCAT_IMPL(a, b)

#define TEST(Suite, Name)                                                                           \
    static void ZHONGNAN_GTEST_CONCAT(zhongnan_test_body_, ZHONGNAN_GTEST_CONCAT(Suite, Name))();   \
    static const ::zhongnan_gtest_compat::Registrar ZHONGNAN_GTEST_CONCAT(                          \
        zhongnan_test_reg_, ZHONGNAN_GTEST_CONCAT(Suite, Name))(                                    \
        #Suite, #Name,                                                                              \
        &ZHONGNAN_GTEST_CONCAT(zhongnan_test_body_, ZHONGNAN_GTEST_CONCAT(Suite, Name)));           \
    static void ZHONGNAN_GTEST_CONCAT(zhongnan_test_body_, ZHONGNAN_GTEST_CONCAT(Suite, Name))()

#define ZHONGNAN_CHECK_BOOL(expr, expected, fatal)                                                  \
    do {                                                                                            \
        if (static_cast<bool>(expr) != (expected)) {                                                \
            ::zhongnan_gtest_compat::record_failure(                                                \
                __FILE__, __LINE__,                                                                 \
                std::string("Expected ") + #expr + ((expected) ? " to be true" : " to be false"),   \
                (fatal));                                                                           \
        }                                                                                           \
    } while (false)

#define ZHONGNAN_CHECK_BIN(lhs, rhs, op, fatal)                                                     \
    do {                                                                                            \
        const auto& zhongnan_lhs_ = (lhs);                                                          \
        const auto& zhongnan_rhs_ = (rhs);                                                          \
        if (!(zhongnan_lhs_ op zhongnan_rhs_)) {                                                    \
            ::zhongnan_gtest_compat::record_failure(                                                \
                __FILE__, __LINE__,                                                                 \
                ::zhongnan_gtest_compat::format_comparison(#lhs, #op, #rhs,                         \
                                                           zhongnan_lhs_, zhongnan_rhs_),           \
                (fatal));                                                                           \
        }                                                                                           \
    } while (false)

#define EXPECT_TRUE(expr) ZHONGNAN_CHECK_BOOL(expr, true, false)
#define EXPECT_FALSE(expr) ZHONGNAN_CHECK_BOOL(expr, false, false)
#define ASSERT_TRUE(expr) ZHONGNAN_CHECK_BOOL(expr, true, true)
#define ASSERT_FALSE(expr) ZHONGNAN_CHECK_BOOL(expr, false, true)

#define EXPECT_EQ(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, ==, false)
#define EXPECT_NE(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, !=, false)
#define EXPECT_LT(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, <, false)
#define EXPECT_LE(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, <=, false)
#define EXPECT_GT(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, >, false)
#define EXPECT_GE(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, >=, false)

#define ASSERT_EQ(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, ==, true)
#define ASSERT_NE(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, !=, true)
#define ASSERT_LT(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, <, true)
#define ASSERT_LE(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, <=, true)
#define ASSERT_GT(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, >, true)
#define ASSERT_GE(lhs, rhs) ZHONGNAN_CHECK_BIN(lhs, rhs, >=, true)

#define EXPECT_NO_THROW(stmt)                                                                       \
    do {                                                                                            \
        try {                                                                                       \
            stmt;                                                                                   \
        } catch (const std::exception& ex) {                                                        \
            ::zhongnan_gtest_compat::record_failure(                                                \
                __FILE__, __LINE__, std::string("Unexpected exception: ") + ex.what(), false);      \
        } catch (...) {                                                                             \
            ::zhongnan_gtest_compat::record_failure(                                                \
                __FILE__, __LINE__, "Unexpected non-standard exception", false);                    \
        }                                                                                           \
    } while (false)

#define EXPECT_THROW(stmt, exc_type)                                                                \
    do {                                                                                            \
        bool zhongnan_caught_ = false;                                                              \
        try {                                                                                       \
            stmt;                                                                                   \
        } catch (const exc_type&) {                                                                 \
            zhongnan_caught_ = true;                                                                \
        } catch (...) {                                                                             \
            ::zhongnan_gtest_compat::record_failure(                                                \
                __FILE__, __LINE__, "Caught unexpected exception type", false);                     \
            zhongnan_caught_ = true;                                                                \
        }                                                                                           \
        if (!zhongnan_caught_) {                                                                    \
            ::zhongnan_gtest_compat::record_failure(                                                \
                __FILE__, __LINE__, std::string("Expected exception ") + #exc_type, false);         \
        }                                                                                           \
    } while (false)

#define SUCCEED() ((void)0)
#define FAIL() ::zhongnan_gtest_compat::record_failure(__FILE__, __LINE__, "FAIL()", true)

int main(int /*argc*/, char** /*argv*/) {
    int passed = 0;
    int failed = 0;
    for (const auto& test : ::zhongnan_gtest_compat::registry()) {
        ::zhongnan_gtest_compat::current_failures() = 0;
        std::cout << "[ RUN      ] " << test.suite << '.' << test.name << '\n';
        try {
            test.body();
        } catch (const ::zhongnan_gtest_compat::FatalAssertionFailure&) {
            // Already recorded.
        } catch (const std::exception& ex) {
            ::zhongnan_gtest_compat::record_failure(__FILE__, __LINE__,
                                                    std::string("Uncaught exception: ") + ex.what(), false);
        } catch (...) {
            ::zhongnan_gtest_compat::record_failure(__FILE__, __LINE__,
                                                    "Uncaught non-standard exception", false);
        }
        if (::zhongnan_gtest_compat::current_failures() == 0) {
            std::cout << "[       OK ] " << test.suite << '.' << test.name << '\n';
            ++passed;
        } else {
            std::cout << "[  FAILED  ] " << test.suite << '.' << test.name << '\n';
            ++failed;
        }
    }
    std::cout << "[==========] " << (passed + failed) << " tests ran. "
              << passed << " passed, " << failed << " failed.\n";
    return failed == 0 ? 0 : 1;
}
