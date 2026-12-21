// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_TEST_FRAMEWORK_H
#define KINESIS_TEST_FRAMEWORK_H

#include <cstdio>
#include <string>
#include <vector>

struct TestCase {
    const char *name;
    void (*fn)();
};

std::vector<TestCase> &test_registry();
int &test_failure_count();
int &test_check_count();

struct TestRegistrar {
    TestRegistrar(const char *name, void (*fn)()) {
        TestCase tc;
        tc.name = name;
        tc.fn = fn;
        test_registry().push_back(tc);
    }
};

#define TEST(name)                                                             \
    static void test_fn_##name();                                              \
    static TestRegistrar test_reg_##name(#name, test_fn_##name);               \
    static void test_fn_##name()

#define CHECK(cond)                                                            \
    do {                                                                       \
        ++test_check_count();                                                  \
        if (!(cond)) {                                                         \
            ++test_failure_count();                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                      \
    } while (0)

#define CHECK_EQ_INT(actual, expected)                                         \
    do {                                                                       \
        ++test_check_count();                                                  \
        long a_ = static_cast<long>(actual);                                   \
        long e_ = static_cast<long>(expected);                                 \
        if (a_ != e_) {                                                        \
            ++test_failure_count();                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s (got %ld, want %ld)\n", \
                         __FILE__, __LINE__, #actual, #expected, a_, e_);       \
        }                                                                      \
    } while (0)

#define CHECK_EQ_STR(actual, expected)                                         \
    do {                                                                       \
        ++test_check_count();                                                  \
        const std::string a_ = (actual);                                       \
        const std::string e_ = (expected);                                     \
        if (a_ != e_) {                                                        \
            ++test_failure_count();                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s\n  got:  [%s]\n  want: [%s]\n", \
                         __FILE__, __LINE__, #actual, #expected,               \
                         a_.c_str(), e_.c_str());                              \
        }                                                                      \
    } while (0)

#endif
