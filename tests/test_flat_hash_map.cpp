#include <map>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>

#include "ctr/flat_hash_map.hpp"
#include "minitest.hpp"
#include "tracked.hpp"

using ctr::FlatHashMap;

namespace {

// Forces long collision chains to stress Robin Hood displacement and backward-shift deletion.
struct BadHash {
    std::size_t operator()(int k) const { return static_cast<std::size_t>(k) % 3; }
};

}  // namespace

TEST(flat_hash_map_insert_find_erase) {
    FlatHashMap<int, std::string> m;
    CHECK(m.empty());
    CHECK(m.insert(1, "one").second);
    CHECK(m.insert(2, "two").second);
    CHECK(!m.insert(1, "uno").second);  // existing key is kept
    CHECK(m.size() == 2);
    CHECK(m.find(1)->second == "one");
    CHECK(m.find(3) == m.end());
    CHECK(m.contains(2) && !m.contains(3));
    CHECK(m.erase(1));
    CHECK(!m.erase(1));
    CHECK(m.size() == 1 && !m.contains(1));
}

TEST(flat_hash_map_subscript_and_at) {
    FlatHashMap<std::string, int> m;
    m["a"] = 1;
    m["a"] += 5;
    ++m["b"];
    CHECK(m.at("a") == 6 && m.at("b") == 1);
    CHECK_THROWS(m.at("c"), std::out_of_range);
    CHECK(m.size() == 2);
}

TEST(flat_hash_map_empty_map_operations_are_safe) {
    FlatHashMap<int, int> m;
    CHECK(m.find(1) == m.end());
    CHECK(!m.erase(1));
    CHECK(m.begin() == m.end());
    CHECK(m.bucket_count() == 0);
    m.clear();
}

TEST(flat_hash_map_growth_keeps_all_entries) {
    FlatHashMap<int, int> m;
    for (int i = 0; i < 10000; ++i) m.insert(i, i * 2);
    CHECK(m.size() == 10000);
    CHECK(m.load_factor() <= 0.8);
    for (int i = 0; i < 10000; ++i) {
        auto it = m.find(i);
        CHECK(it != m.end() && it->second == i * 2);
    }
}

TEST(flat_hash_map_iteration_visits_each_entry_once) {
    FlatHashMap<int, int> m;
    long long expected = 0;
    for (int i = 1; i <= 500; ++i) {
        m.insert(i, i);
        expected += i;
    }
    long long sum = 0;
    std::size_t count = 0;
    for (const auto& kv : m) {
        sum += kv.first;
        ++count;
    }
    CHECK(count == 500 && sum == expected);
    const FlatHashMap<int, int>& cm = m;
    FlatHashMap<int, int>::const_iterator ci = m.begin();  // iterator converts to const_iterator
    CHECK(ci != cm.end());
}

TEST(flat_hash_map_matches_unordered_map_under_random_operations) {
    std::mt19937 gen(3);
    FlatHashMap<int, int> m;
    std::unordered_map<int, int> ref;
    for (int step = 0; step < 100000; ++step) {
        const int key = static_cast<int>(gen() % 2000);
        const unsigned op = gen() % 3;
        if (op == 0) {
            const int val = static_cast<int>(gen());
            CHECK(m.insert(key, val).second == ref.emplace(key, val).second);
        } else if (op == 1) {
            CHECK(m.erase(key) == (ref.erase(key) == 1));
        } else {
            auto it = m.find(key);
            auto rit = ref.find(key);
            CHECK((it != m.end()) == (rit != ref.end()));
            if (it != m.end() && rit != ref.end()) CHECK(it->second == rit->second);
        }
        CHECK(m.size() == ref.size());
    }
    for (const auto& kv : ref) CHECK(m.at(kv.first) == kv.second);
}

TEST(flat_hash_map_survives_heavy_collisions) {
    std::mt19937 gen(8);
    FlatHashMap<int, int, BadHash> m;
    std::map<int, int> ref;
    for (int step = 0; step < 20000; ++step) {
        const int key = static_cast<int>(gen() % 300);
        if (gen() % 2) {
            const int val = static_cast<int>(gen());
            m.insert(key, val);
            ref.emplace(key, val);
        } else {
            CHECK(m.erase(key) == (ref.erase(key) == 1));
        }
    }
    CHECK(m.size() == ref.size());
    for (const auto& kv : ref) CHECK(m.at(kv.first) == kv.second);
    std::size_t seen = 0;
    for (const auto& kv : m) {
        CHECK(ref.count(kv.first) == 1);
        ++seen;
    }
    CHECK(seen == ref.size());
}

TEST(flat_hash_map_constructs_and_destroys_every_value_exactly_once) {
    CHECK(Tracked::live() == 0);
    {
        FlatHashMap<int, Tracked> m;
        for (int i = 0; i < 1000; ++i) m.insert(i, Tracked(i));
        for (int i = 0; i < 1000; i += 2) m.erase(i);
        CHECK(Tracked::live() == 500);
        FlatHashMap<int, Tracked> copy(m);
        CHECK(Tracked::live() == 1000);
        m.clear();
        CHECK(Tracked::live() == 500);
    }
    CHECK(Tracked::live() == 0);
}

TEST(flat_hash_map_supports_move_only_values) {
    FlatHashMap<int, std::unique_ptr<int>> m;
    for (int i = 0; i < 200; ++i) m.insert(i, std::unique_ptr<int>(new int(i * 3)));
    for (int i = 0; i < 200; i += 3) m.erase(i);
    for (int i = 0; i < 200; ++i) {
        if (i % 3 == 0) CHECK(!m.contains(i));
        else CHECK(*m.at(i) == i * 3);
    }
}

TEST(flat_hash_map_copy_and_move) {
    FlatHashMap<std::string, int> a;
    for (int i = 0; i < 100; ++i) a.insert(std::to_string(i), i);
    FlatHashMap<std::string, int> b(a);
    b["0"] = 999;
    CHECK(a.at("0") == 0 && b.at("0") == 999);
    FlatHashMap<std::string, int> c(std::move(a));
    CHECK(c.size() == 100 && a.empty() && a.find("1") == a.end());
    FlatHashMap<std::string, int> d;
    d = c;
    CHECK(d.size() == 100 && d.at("99") == 99);
    d = std::move(b);
    CHECK(d.at("0") == 999);
    FlatHashMap<std::string, int>& self = d;
    d = self;
    CHECK(d.size() == 100);
}

TEST(flat_hash_map_reserve_avoids_rehash_and_clear_keeps_capacity) {
    FlatHashMap<int, int> m;
    m.reserve(1000);
    const std::size_t buckets = m.bucket_count();
    for (int i = 0; i < 1000; ++i) m.insert(i, i);
    CHECK(m.bucket_count() == buckets);
    m.clear();
    CHECK(m.empty() && m.bucket_count() == buckets);
    CHECK(m.insert(5, 5).second);
}
