#pragma once

#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

/// A tiny test framework: TEST(name) { ... } registers a test by itself, and a failed CHECK prints its line and
/// goes on, so one run shows every broken expectation.
namespace check {

struct Test {
    const char* name;
    std::function<void()> run;
};

inline std::vector<Test>& registry() {
    static std::vector<Test> tests;
    return tests;
}

inline int& failureCount() {
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> run) { registry().push_back({name, std::move(run)}); }
};

inline void fail(const char* file, int line, const std::string& message) {
    ++failureCount();
    std::cout << "    FAILED " << file << ':' << line << ": " << message << '\n';
}

inline void isTrue(bool condition, const char* expression, const char* file, int line) {
    if (!condition) fail(file, line, expression);
}

template <typename Expected, typename Actual>
void areEqual(const Expected& expected, const Actual& actual, const char* expression, const char* file, int line) {
    if (expected == actual) return;
    std::cout << "    got " << actual << ", expected " << expected << '\n';
    fail(file, line, expression);
}

}  // namespace check

#define TEST(name)                                         \
    static void name();                                    \
    static const check::Registrar name##Registrar(#name, name); \
    static void name()
#define CHECK(condition) check::isTrue((condition), #condition, __FILE__, __LINE__)
#define CHECK_EQ(expected, actual) check::areEqual((expected), (actual), #actual, __FILE__, __LINE__)
