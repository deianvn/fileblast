#pragma once

#include <cstdio>
#include <exception>
#include <stdexcept>
#include <string>

namespace fileblast::test {

#define FB_REQUIRE(cond, msg)                                                       \
    do {                                                                            \
        if (!(cond)) {                                                              \
            throw std::runtime_error(                                               \
                std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " +     \
                std::string(msg)                                                    \
            );                                                                      \
        }                                                                           \
    } while (false)

inline int runTestSuite(const char* name, void (*fn)()) {
    try {
        fn();
        std::printf("[PASS] %s\n", name);
        return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "[FAIL] %s: %s\n", name, ex.what());
        return 1;
    }
}

} // namespace fileblast::test
