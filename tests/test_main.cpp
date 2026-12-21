// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

std::vector<TestCase> &test_registry() {
    static std::vector<TestCase> registry;
    return registry;
}

int &test_failure_count() {
    static int count = 0;
    return count;
}

int &test_check_count() {
    static int count = 0;
    return count;
}

int main() {
    std::vector<TestCase> &cases = test_registry();
    std::printf("running %lu tests\n", static_cast<unsigned long>(cases.size()));
    for (size_t i = 0; i < cases.size(); ++i) {
        cases[i].fn();
    }
    std::printf("%d checks, %d failures\n", test_check_count(), test_failure_count());
    return test_failure_count() == 0 ? 0 : 1;
}
