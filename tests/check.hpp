#pragma once

#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <vector>

inline void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct TestCase {
    const char* name;
    std::function<void()> run;
};

// Runs every case, reports each failure, and prints "<file>: N cases passed" when all pass.
inline int run_cases(const char* file, const std::vector<TestCase>& cases) {
    int failed = 0;
    for (const auto& test : cases) {
        try {
            test.run();
        } catch (const std::exception& error) {
            std::cerr << file << ": " << test.name << " failed: " << error.what() << '\n';
            ++failed;
        }
    }
    if (failed) return 1;
    std::cout << file << ": " << cases.size() << " cases passed\n";
    return 0;
}
