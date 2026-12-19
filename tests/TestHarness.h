#pragma once

// Minimal dependency-free test harness for the mathematical core. Qt Test is
// used only for desktop-facing tests; the core must be independently testable.

#include <cmath>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace equilorien::testing {

struct TestCase {
    std::string name;
    std::function<void()> function;
};

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

inline int& failureCount()
{
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(std::string name, std::function<void()> function)
    {
        registry().push_back(TestCase{std::move(name), std::move(function)});
    }
};

inline void recordFailure(const char* file, int line, const std::string& message)
{
    ++failureCount();
    std::cerr << "  FAIL " << file << ":" << line << "  " << message << "\n";
}

inline int runAll()
{
    int executed = 0;
    for (const auto& test : registry()) {
        const int before = failureCount();
        std::cout << "[ RUN  ] " << test.name << "\n";
        try {
            test.function();
        } catch (const std::exception& exception) {
            recordFailure(__FILE__, __LINE__, std::string("uncaught exception: ") + exception.what());
        } catch (...) {
            recordFailure(__FILE__, __LINE__, "uncaught non-standard exception");
        }
        ++executed;
        std::cout << (failureCount() == before ? "[  OK  ] " : "[ FAIL ] ") << test.name << "\n";
    }
    std::cout << executed << " tests, " << failureCount() << " failures\n";
    return failureCount() == 0 ? 0 : 1;
}

template <typename A, typename B>
void checkEqual(const char* file, int line, const A& actual, const B& expected)
{
    if (!(actual == expected)) {
        std::ostringstream stream;
        stream << "expected equality";
        recordFailure(file, line, stream.str());
    }
}

inline void checkNear(const char* file, int line, double actual, double expected, double tolerance)
{
    if (!(std::fabs(actual - expected) <= tolerance)) {
        std::ostringstream stream;
        stream << "expected " << expected << " +/- " << tolerance << ", got " << actual;
        recordFailure(file, line, stream.str());
    }
}

template <typename T>
void checkTrue(const char* file, int line, T&& condition, const char* expression)
{
    if (!static_cast<bool>(condition)) {
        recordFailure(file, line, std::string("expected true: ") + expression);
    }
}

} // namespace equilorien::testing

#define TEST(name)                                                                     \
    static void name##_impl();                                                         \
    static ::equilorien::testing::Registrar name##_registrar(#name, &name##_impl);      \
    static void name##_impl()

#define EXPECT_TRUE(expression) ::equilorien::testing::checkTrue(__FILE__, __LINE__, (expression), #expression)
#define EXPECT_FALSE(expression) ::equilorien::testing::checkTrue(__FILE__, __LINE__, !(expression), "!" #expression)
#define EXPECT_EQ(actual, expected) ::equilorien::testing::checkEqual(__FILE__, __LINE__, (actual), (expected))
#define EXPECT_NEAR(actual, expected, tolerance) \
    ::equilorien::testing::checkNear(__FILE__, __LINE__, (actual), (expected), (tolerance))
