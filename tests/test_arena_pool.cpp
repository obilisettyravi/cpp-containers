#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

#include "ctr/arena.hpp"
#include "ctr/object_pool.hpp"
#include "minitest.hpp"
#include "tracked.hpp"

using ctr::Arena;
using ctr::ArenaAllocator;
using ctr::ObjectPool;

TEST(arena_respects_alignment) {
    Arena arena(1024);
    for (int i = 0; i < 50; ++i) {
        arena.allocate(1, 1);  // deliberately misalign the bump pointer
        void* p8 = arena.allocate(8, 8);
        void* p64 = arena.allocate(10, 64);
        CHECK(reinterpret_cast<std::uintptr_t>(p8) % 8 == 0);
        CHECK(reinterpret_cast<std::uintptr_t>(p64) % 64 == 0);
    }
}

TEST(arena_allocations_do_not_overlap_and_are_writable) {
    Arena arena(256);
    std::vector<unsigned char*> blocks;
    for (int i = 0; i < 100; ++i) {
        unsigned char* p = static_cast<unsigned char*>(arena.allocate(24, 8));
        for (int j = 0; j < 24; ++j) p[j] = static_cast<unsigned char>(i);
        blocks.push_back(p);
    }
    for (int i = 0; i < 100; ++i)
        for (int j = 0; j < 24; ++j) CHECK(blocks[i][j] == static_cast<unsigned char>(i));
}

TEST(arena_adds_chunks_and_handles_oversized_requests) {
    Arena arena(128);
    arena.allocate(100, 8);
    CHECK(arena.num_chunks() == 1);
    arena.allocate(100, 8);
    CHECK(arena.num_chunks() == 2);
    void* big = arena.allocate(10000, 16);
    CHECK(big != nullptr);
    CHECK(arena.bytes_reserved() >= 10000 + 256);
    CHECK(arena.bytes_used() == 10200);
}

TEST(arena_reset_reuses_first_chunk) {
    Arena arena(128);
    void* first = arena.allocate(64, 8);
    arena.allocate(500, 8);
    arena.allocate(500, 8);
    CHECK(arena.num_chunks() == 3);
    arena.reset();
    CHECK(arena.num_chunks() == 1 && arena.bytes_used() == 0);
    CHECK(arena.allocate(64, 8) == first);
}

TEST(arena_rejects_bad_arguments) {
    CHECK_THROWS(Arena(0), std::invalid_argument);
    Arena arena;
    CHECK_THROWS(arena.allocate(8, 0), std::invalid_argument);
    CHECK_THROWS(arena.allocate(8, 3), std::invalid_argument);
    CHECK(arena.allocate(0, 1) != nullptr);
}

TEST(arena_allocator_works_with_std_containers) {
    Arena arena;
    {
        std::vector<int, ArenaAllocator<int>> v{ArenaAllocator<int>(arena)};
        for (int i = 0; i < 1000; ++i) v.push_back(i);
        for (int i = 0; i < 1000; ++i) CHECK(v[i] == i);

        using Node = std::pair<const int, double>;
        std::map<int, double, std::less<int>, ArenaAllocator<Node>> m{
            std::less<int>(), ArenaAllocator<Node>(arena)};
        for (int i = 0; i < 100; ++i) m[i] = i * 0.5;
        CHECK(m.size() == 100 && m.at(99) == 49.5);
    }
    CHECK(arena.bytes_used() > 0);
    CHECK(ArenaAllocator<int>(arena) == ArenaAllocator<double>(arena));
    Arena other;
    CHECK(ArenaAllocator<int>(arena) != ArenaAllocator<int>(other));
}

TEST(object_pool_reuses_freed_slots) {
    ObjectPool<int, 4> pool;
    int* a = pool.create(1);
    int* b = pool.create(2);
    CHECK(*a == 1 && *b == 2 && a != b);
    CHECK(pool.live() == 2);
    pool.destroy(a);
    int* c = pool.create(3);
    CHECK(c == a);  // most recently freed slot comes back first
    CHECK(*c == 3 && *b == 2);
    pool.destroy(b);
    pool.destroy(c);
    CHECK(pool.live() == 0);
}

TEST(object_pool_grows_in_blocks_and_keeps_objects_valid) {
    ObjectPool<long long, 8> pool;
    std::vector<long long*> objs;
    for (int i = 0; i < 100; ++i) objs.push_back(pool.create(i));
    CHECK(pool.capacity() == 104);  // 13 blocks of 8
    for (int i = 0; i < 100; ++i) CHECK(*objs[i] == i);
    for (auto* p : objs) pool.destroy(p);
    CHECK(pool.live() == 0);
}

TEST(object_pool_runs_constructors_and_destructors) {
    CHECK(Tracked::live() == 0);
    {
        ObjectPool<Tracked, 4> pool;
        std::vector<Tracked*> objs;
        for (int i = 0; i < 10; ++i) objs.push_back(pool.create(i));
        CHECK(Tracked::live() == 10);
        for (int i = 0; i < 10; i += 2) pool.destroy(objs[i]);
        CHECK(Tracked::live() == 5);
        for (int i = 1; i < 10; i += 2) pool.destroy(objs[i]);
    }
    CHECK(Tracked::live() == 0);
}

namespace {
struct ThrowsOnConstruct {
    explicit ThrowsOnConstruct(bool fail) {
        if (fail) throw std::runtime_error("ctor failed");
    }
};
}  // namespace

TEST(object_pool_recovers_when_constructor_throws) {
    ObjectPool<ThrowsOnConstruct, 2> pool;
    CHECK_THROWS(pool.create(true), std::runtime_error);
    CHECK(pool.live() == 0);
    ThrowsOnConstruct* ok = pool.create(false);
    CHECK(pool.live() == 1);
    pool.destroy(ok);
}
