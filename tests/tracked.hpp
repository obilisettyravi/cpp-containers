#pragma once

#include <stdexcept>

// Counts live instances so tests can detect leaks and double destruction.
struct Tracked {
    static int& live() {
        static int n = 0;
        return n;
    }
    int value;
    explicit Tracked(int v = 0) : value(v) { ++live(); }
    Tracked(const Tracked& o) : value(o.value) { ++live(); }
    Tracked(Tracked&& o) noexcept : value(o.value) {
        o.value = -1;
        ++live();
    }
    Tracked& operator=(const Tracked&) = default;
    Tracked& operator=(Tracked&& o) noexcept {
        value = o.value;
        o.value = -1;
        return *this;
    }
    ~Tracked() { --live(); }
};

// Copy-only type whose copy constructor throws once a shared budget runs out.
struct Fragile {
    static int& budget() {
        static int n = 0;
        return n;
    }
    static int& live() {
        static int n = 0;
        return n;
    }
    int value;
    explicit Fragile(int v) : value(v) { ++live(); }
    Fragile(const Fragile& o) : value(o.value) {
        if (budget()-- <= 0) throw std::runtime_error("copy budget exhausted");
        ++live();
    }
    ~Fragile() { --live(); }
};
