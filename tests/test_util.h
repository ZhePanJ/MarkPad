#pragma once

#include <iostream>
#include <sstream>
#include <string>
#include <utility>

namespace test {

inline int g_failures = 0;

inline void ReportFailure(const char* file, int line, const std::string& message)
{
    ++g_failures;
    std::cerr << file << ":" << line << ": FAIL: " << message << "\n";
}

template <typename T>
auto StreamValue(const T& value, int)
    -> decltype(std::declval<std::ostream&>() << value, std::string())
{
    std::ostringstream os;
    os << value;
    return os.str();
}

template <typename T>
std::string StreamValue(const T&, long)
{
    return "<unprintable>";
}

}  // namespace test

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            ::test::ReportFailure(__FILE__, __LINE__, "CHECK(" #cond ")");       \
        }                                                                        \
    } while (0)

#define CHECK_EQ(actual, expected)                                                       \
    do {                                                                                 \
        const auto actualValue = (actual);                                               \
        const auto expectedValue = (expected);                                           \
        if (!(actualValue == expectedValue)) {                                           \
            ::test::ReportFailure(__FILE__, __LINE__,                                    \
                                  std::string("CHECK_EQ(" #actual ", " #expected ")") +  \
                                      " actual=" + ::test::StreamValue(actualValue, 0) + \
                                      " expected=" + ::test::StreamValue(expectedValue, 0)); \
        }                                                                                \
    } while (0)

#define TEST_MAIN_RESULT() (::test::g_failures == 0 ? 0 : 1)
