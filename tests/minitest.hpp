#pragma once

// Minimal header-only test harness so the project builds with no dependencies.
#include <cmath>
#include <cstdio>
#include <vector>

namespace minitest {

struct Case {
    const char* name;
    void (*fn)();
};

inline std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}

inline int& failures() {
    static int f = 0;
    return f;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back(Case{name, fn}); }
};

}  // namespace minitest

#define TEST(name)                                                  \
    static void name();                                             \
    static minitest::Registrar registrar_##name(#name, &name);      \
    static void name()

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            ++minitest::failures();                                              \
        }                                                                        \
    } while (0)

// Passes only if `expr` throws exception type `ex`.
#define CHECK_THROWS(expr, ex)                                                         \
    do {                                                                               \
        bool thrown_ = false;                                                          \
        try {                                                                          \
            expr;                                                                      \
        } catch (const ex&) {                                                          \
            thrown_ = true;                                                            \
        }                                                                              \
        if (!thrown_) {                                                                \
            std::printf("  FAIL %s:%d: expected %s to throw\n", __FILE__, __LINE__, #expr); \
            ++minitest::failures();                                                    \
        }                                                                              \
    } while (0)
