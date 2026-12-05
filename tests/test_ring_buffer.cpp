#include <deque>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

#include "ctr/ring_buffer.hpp"
#include "minitest.hpp"
#include "tracked.hpp"

using ctr::RingBuffer;

TEST(ring_buffer_rejects_zero_capacity) {
    CHECK_THROWS(RingBuffer<int>(0), std::invalid_argument);
}

TEST(ring_buffer_fifo_order_and_full_detection) {
    RingBuffer<int> rb(3);
    CHECK(rb.empty());
    CHECK(rb.try_push(1) && rb.try_push(2) && rb.try_push(3));
    CHECK(rb.full());
    CHECK(!rb.try_push(4));
    CHECK(rb.front() == 1 && rb.back() == 3);
    rb.pop_front();
    CHECK(rb.front() == 2 && rb.size() == 2);
    CHECK(rb.try_push(4));
    CHECK(rb[0] == 2 && rb[1] == 3 && rb[2] == 4);  // wrapped around the end of the storage
}

TEST(ring_buffer_push_overwrite_drops_oldest) {
    RingBuffer<int> rb(3);
    for (int i = 1; i <= 7; ++i) rb.push_overwrite(i);
    CHECK(rb.size() == 3);
    CHECK(rb[0] == 5 && rb[1] == 6 && rb[2] == 7);
}

TEST(ring_buffer_at_checks_bounds) {
    RingBuffer<int> rb(4);
    rb.try_push(1);
    CHECK(rb.at(0) == 1);
    CHECK_THROWS(rb.at(1), std::out_of_range);
}

TEST(ring_buffer_works_with_non_default_constructible_and_move_only_types) {
    RingBuffer<std::unique_ptr<int>> rb(2);
    CHECK(rb.try_push(std::unique_ptr<int>(new int(1))));
    CHECK(rb.try_push(std::unique_ptr<int>(new int(2))));
    CHECK(*rb.front() == 1);
    rb.push_overwrite(std::unique_ptr<int>(new int(3)));
    CHECK(*rb[0] == 2 && *rb[1] == 3);

    RingBuffer<Tracked> t(2);
    CHECK(t.try_emplace(9));
    CHECK(t.front().value == 9);
}

TEST(ring_buffer_destroys_every_element_exactly_once) {
    CHECK(Tracked::live() == 0);
    {
        RingBuffer<Tracked> rb(5);
        for (int i = 0; i < 12; ++i) rb.push_overwrite(Tracked(i));
        CHECK(Tracked::live() == 5);
        rb.pop_front();
        CHECK(Tracked::live() == 4);
        rb.clear();
        CHECK(Tracked::live() == 0);
        rb.try_emplace(1);
    }
    CHECK(Tracked::live() == 0);
}

TEST(ring_buffer_move_transfers_ownership) {
    RingBuffer<std::string> a(3);
    a.try_push("x");
    a.try_push("y");
    RingBuffer<std::string> b(std::move(a));
    CHECK(b.size() == 2 && b[1] == "y");
    CHECK(a.empty() && a.capacity() == 0);
    CHECK(!a.try_push("z"));  // moved-from buffer has no storage and must refuse, not crash
    RingBuffer<std::string> c(1);
    c = std::move(b);
    CHECK(c.size() == 2 && c.front() == "x");
}

TEST(ring_buffer_matches_deque_model_under_random_operations) {
    std::mt19937 gen(5);
    const std::size_t cap = 17;
    RingBuffer<int> rb(cap);
    std::deque<int> model;
    for (int step = 0; step < 50000; ++step) {
        const unsigned op = gen() % 4;
        if (op < 2) {
            const int x = static_cast<int>(gen());
            const bool ok = rb.try_push(x);
            CHECK(ok == (model.size() < cap));
            if (ok) model.push_back(x);
        } else if (op == 2) {
            if (!model.empty()) {
                rb.pop_front();
                model.pop_front();
            }
        } else {
            const int x = static_cast<int>(gen());
            rb.push_overwrite(x);
            if (model.size() == cap) model.pop_front();
            model.push_back(x);
        }
        CHECK(rb.size() == model.size());
        if (!model.empty()) CHECK(rb.front() == model.front() && rb.back() == model.back());
    }
    for (std::size_t i = 0; i < model.size(); ++i) CHECK(rb[i] == model[i]);
}
