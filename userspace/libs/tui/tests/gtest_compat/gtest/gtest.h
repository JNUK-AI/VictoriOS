#pragma once

#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace gtest_compat {

struct TestCase {
    std::string suite;
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> cases {};
    return cases;
}

inline int& currentFailures()
{
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* suite, const char* name, std::function<void()> fn)
    {
        registry().push_back(TestCase { suite, name, std::move(fn) });
    }
};

struct FatalAbort : std::exception {};

inline void recordFailure(const char* file, int line, const std::string& msg)
{
    ++currentFailures();
    std::cerr << file << ":" << line << ": Failure: " << msg << "\n";
}

} // namespace gtest_compat

#define GTEST_COMPAT_CONCAT_IMPL(a, b) a##b
#define GTEST_COMPAT_CONCAT(a, b) GTEST_COMPAT_CONCAT_IMPL(a, b)

#define TEST(SuiteName, TestName)                                                                                      \
    static void GTEST_COMPAT_CONCAT(TestFn_, GTEST_COMPAT_CONCAT(SuiteName, TestName))();                              \
    static ::gtest_compat::Registrar GTEST_COMPAT_CONCAT(Reg_, GTEST_COMPAT_CONCAT(SuiteName, TestName))(              \
        #SuiteName, #TestName, &GTEST_COMPAT_CONCAT(TestFn_, GTEST_COMPAT_CONCAT(SuiteName, TestName)));               \
    static void GTEST_COMPAT_CONCAT(TestFn_, GTEST_COMPAT_CONCAT(SuiteName, TestName))()

#define EXPECT_TRUE(cond)                                                                                              \
    do {                                                                                                               \
        if (!(cond))                                                                                                   \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected true: " #cond);                                \
    } while (false)

#define EXPECT_FALSE(cond)                                                                                             \
    do {                                                                                                               \
        if ((cond))                                                                                                    \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected false: " #cond);                               \
    } while (false)

#define EXPECT_EQ(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs == _rhs))                                                                                           \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected equality: " #a " == " #b);                     \
    } while (false)

#define EXPECT_NE(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs != _rhs))                                                                                           \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected inequality: " #a " != " #b);                   \
    } while (false)

#define EXPECT_LE(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs <= _rhs))                                                                                           \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected <=: " #a " <= " #b);                           \
    } while (false)

#define EXPECT_LT(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs < _rhs))                                                                                            \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected <: " #a " < " #b);                             \
    } while (false)

#define EXPECT_GE(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs >= _rhs))                                                                                           \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected >=: " #a " >= " #b);                           \
    } while (false)

#define EXPECT_GT(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs > _rhs))                                                                                            \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected >: " #a " > " #b);                             \
    } while (false)

#define EXPECT_NEAR(a, b, eps)                                                                                         \
    do {                                                                                                               \
        if (std::fabs(static_cast<double>(a) - static_cast<double>(b)) > static_cast<double>(eps))                     \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Expected near: " #a " ~= " #b);                         \
    } while (false)

#define ASSERT_TRUE(cond)                                                                                              \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Asserted true: " #cond);                                \
            throw ::gtest_compat::FatalAbort {};                                                                       \
        }                                                                                                              \
    } while (false)

#define ASSERT_EQ(a, b)                                                                                                \
    do {                                                                                                               \
        const auto& _lhs = (a);                                                                                        \
        const auto& _rhs = (b);                                                                                        \
        if (!(_lhs == _rhs)) {                                                                                         \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Asserted equality: " #a " == " #b);                     \
            throw ::gtest_compat::FatalAbort {};                                                                       \
        }                                                                                                              \
    } while (false)

#define ASSERT_FALSE(cond)                                                                                             \
    do {                                                                                                               \
        if ((cond)) {                                                                                                  \
            ::gtest_compat::recordFailure(__FILE__, __LINE__, "Asserted false: " #cond);                               \
            throw ::gtest_compat::FatalAbort {};                                                                       \
        }                                                                                                              \
    } while (false)

int main()
{
    int failedSuites  = 0;
    const auto& cases = ::gtest_compat::registry();
    std::cout << "[==========] Running " << cases.size() << " tests.\n";
    for (const auto& tc : cases) {
        ::gtest_compat::currentFailures() = 0;
        std::cout << "[ RUN      ] " << tc.suite << "." << tc.name << "\n";
        try {
            tc.fn();
        } catch (const ::gtest_compat::FatalAbort&) {
        } catch (const std::exception& ex) {
            ::gtest_compat::recordFailure(__FILE__, __LINE__, ex.what());
        }
        if (::gtest_compat::currentFailures() == 0) {
            std::cout << "[       OK ] " << tc.suite << "." << tc.name << "\n";
        } else {
            std::cout << "[  FAILED  ] " << tc.suite << "." << tc.name << "\n";
            ++failedSuites;
        }
    }
    std::cout << "[==========] " << cases.size() << " tests ran. Failed: " << failedSuites << "\n";
    return failedSuites == 0 ? 0 : 1;
}
