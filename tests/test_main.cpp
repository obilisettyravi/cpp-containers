#include <cstdio>

#include "minitest.hpp"

int main() {
    for (const auto& c : minitest::registry()) {
        const int before = minitest::failures();
        c.fn();
        std::printf("[%s] %s\n", minitest::failures() == before ? " OK " : "FAIL", c.name);
    }
    std::printf("%d failure(s)\n", minitest::failures());
    return minitest::failures() == 0 ? 0 : 1;
}
