#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "ctr/small_vector.hpp"
#include "minitest.hpp"
#include "tracked.hpp"

using ctr::SmallVector;

TEST(small_vector_stays_inline_until_capacity_exceeded) {
    SmallVector<int, 4> v;
    for (int i = 0; i < 4; ++i) v.push_back(i);
    CHECK(!v.on_heap());
    CHECK(v.capacity() == 4);
    v.push_back(4);
    CHECK(v.on_heap());
    CHECK(v.capacity() == 8);
    CHECK(v.size() == 5);
    for (int i = 0; i < 5; ++i) CHECK(v[i] == i);
}

TEST(small_vector_basic_operations) {
    SmallVector<std::string, 2> v;
    CHECK(v.empty());
    v.push_back("a");
    v.emplace_back(3, 'b');
    v.push_back(std::string("c"));
    CHECK(v.size() == 3);
    CHECK(v.front() == "a" && v[1] == "bbb" && v.back() == "c");
    v.pop_back();
    CHECK(v.size() == 2);
    CHECK_THROWS(v.at(2), std::out_of_range);
    v.clear();
    CHECK(v.empty());
}

TEST(small_vector_push_back_of_own_element_survives_reallocation) {
    SmallVector<std::string, 2> v;
    v.push_back("first-element-long-enough-to-avoid-sso-0123456789");
    v.push_back("second");
    v.push_back(v[0]);  // triggers growth while the argument aliases storage being moved
    CHECK(v.size() == 3);
    CHECK(v[2] == "first-element-long-enough-to-avoid-sso-0123456789");
    CHECK(v[0] == v[2]);
}

TEST(small_vector_copy_is_independent) {
    SmallVector<int, 2> a;
    for (int i = 0; i < 6; ++i) a.push_back(i);
    SmallVector<int, 2> b(a);
    b[0] = 99;
    CHECK(a[0] == 0);
    CHECK(b.size() == 6);
    SmallVector<int, 2> c;
    c.push_back(7);
    c = a;
    CHECK(c.size() == 6 && c[5] == 5);
}

TEST(small_vector_move_from_heap_steals_buffer) {
    SmallVector<int, 2> a;
    for (int i = 0; i < 10; ++i) a.push_back(i);
    const int* p = a.data();
    SmallVector<int, 2> b(std::move(a));
    CHECK(b.data() == p);
    CHECK(b.size() == 10);
    CHECK(a.empty() && !a.on_heap());
}

TEST(small_vector_move_from_inline_moves_elements) {
    SmallVector<std::string, 4> a;
    a.push_back("x");
    a.push_back("y");
    SmallVector<std::string, 4> b(std::move(a));
    CHECK(b.size() == 2 && b[0] == "x" && b[1] == "y");
    CHECK(a.empty());
    SmallVector<std::string, 4> c;
    c = std::move(b);
    CHECK(c.size() == 2 && c[1] == "y");
}

TEST(small_vector_self_assignment_is_safe) {
    SmallVector<int, 2> a;
    for (int i = 0; i < 5; ++i) a.push_back(i);
    SmallVector<int, 2>& ref = a;
    a = ref;
    CHECK(a.size() == 5 && a[4] == 4);
}

TEST(small_vector_supports_move_only_and_non_default_constructible_types) {
    SmallVector<std::unique_ptr<int>, 2> v;
    for (int i = 0; i < 5; ++i) v.push_back(std::unique_ptr<int>(new int(i)));
    CHECK(v.size() == 5 && *v[4] == 4);
    SmallVector<std::unique_ptr<int>, 2> w(std::move(v));
    CHECK(w.size() == 5 && *w[0] == 0);

    SmallVector<Tracked, 2> t;
    t.emplace_back(5);
    CHECK(t[0].value == 5);
}

TEST(small_vector_constructs_and_destroys_every_element_exactly_once) {
    CHECK(Tracked::live() == 0);
    {
        SmallVector<Tracked, 3> v;
        for (int i = 0; i < 20; ++i) v.emplace_back(i);
        SmallVector<Tracked, 3> copy(v);
        SmallVector<Tracked, 3> moved(std::move(v));
        copy.pop_back();
        copy.clear();
        v = copy;
        CHECK(Tracked::live() == static_cast<int>(moved.size() + copy.size() + v.size()));
    }
    CHECK(Tracked::live() == 0);
}

TEST(small_vector_growth_failure_leaves_container_unchanged) {
    CHECK(Fragile::live() == 0);
    {
        SmallVector<Fragile, 2> v;
        Fragile::budget() = 100;
        v.emplace_back(1);
        v.emplace_back(2);
        Fragile::budget() = 1;  // first relocation copy succeeds, the second throws
        CHECK_THROWS(v.emplace_back(3), std::runtime_error);
        CHECK(v.size() == 2);
        CHECK(v[0].value == 1 && v[1].value == 2);
        CHECK(!v.on_heap());
        CHECK(Fragile::live() == 2);
        Fragile::budget() = 100;
        v.emplace_back(3);
        CHECK(v.size() == 3 && v[2].value == 3);
    }
    CHECK(Fragile::live() == 0);
}

TEST(small_vector_reserve) {
    SmallVector<int, 2> v;
    v.push_back(1);
    v.reserve(100);
    CHECK(v.capacity() >= 100 && v.on_heap());
    CHECK(v.size() == 1 && v[0] == 1);
    v.reserve(10);  // never shrinks
    CHECK(v.capacity() >= 100);
}

TEST(small_vector_matches_std_vector_under_random_operations) {
    std::mt19937 gen(11);
    SmallVector<int, 4> a;
    std::vector<int> b;
    for (int step = 0; step < 20000; ++step) {
        const unsigned op = gen() % 10;
        if (op < 6) {
            const int x = static_cast<int>(gen());
            a.push_back(x);
            b.push_back(x);
        } else if (op < 9) {
            if (!b.empty()) {
                a.pop_back();
                b.pop_back();
            }
        } else if (gen() % 20 == 0) {
            a.clear();
            b.clear();
        }
        CHECK(a.size() == b.size());
        if (!b.empty()) CHECK(a.back() == b.back());
    }
    for (std::size_t i = 0; i < b.size(); ++i) CHECK(a[i] == b[i]);
}
