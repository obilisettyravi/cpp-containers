#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <unordered_map>
#include <vector>

#include "ctr/arena.hpp"
#include "ctr/flat_hash_map.hpp"
#include "ctr/object_pool.hpp"
#include "ctr/ring_buffer.hpp"
#include "ctr/small_vector.hpp"

using Clock = std::chrono::steady_clock;

namespace {

double ms_since(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

void row(const char* name, double ours, double theirs) {
    std::printf("  %-34s %9.2f ms  vs %9.2f ms  (%.2fx)\n", name, ours, theirs, theirs / ours);
}

std::uint64_t g_sink = 0;  // keeps results observable so loops are not optimised away

struct Node {
    std::uint64_t a, b;
};

}  // namespace

int main() {
    std::printf("ours vs standard library, lower is better; ratio > 1 means ours is faster\n\n");

    {
        const std::size_t n = 1000000;
        std::mt19937_64 gen(1);
        std::vector<std::uint64_t> keys(n);
        for (auto& k : keys) k = gen();

        ctr::FlatHashMap<std::uint64_t, std::uint64_t> fm;
        std::unordered_map<std::uint64_t, std::uint64_t> um;

        auto t0 = Clock::now();
        for (auto k : keys) fm.insert(k, k);
        const double fm_ins = ms_since(t0);
        t0 = Clock::now();
        for (auto k : keys) um.emplace(k, k);
        const double um_ins = ms_since(t0);

        t0 = Clock::now();
        for (auto k : keys) g_sink += fm.find(k)->second;
        const double fm_find = ms_since(t0);
        t0 = Clock::now();
        for (auto k : keys) g_sink += um.find(k)->second;
        const double um_find = ms_since(t0);

        t0 = Clock::now();
        for (std::size_t i = 0; i < n; i += 2) fm.erase(keys[i]);
        const double fm_erase = ms_since(t0);
        t0 = Clock::now();
        for (std::size_t i = 0; i < n; i += 2) um.erase(keys[i]);
        const double um_erase = ms_since(t0);

        std::printf("FlatHashMap vs std::unordered_map (%zu uint64 keys)\n", n);
        row("insert", fm_ins, um_ins);
        row("find (all present)", fm_find, um_find);
        row("erase (half)", fm_erase, um_erase);
        std::printf("\n");
    }

    {
        const int iters = 2000000;
        auto t0 = Clock::now();
        for (int i = 0; i < iters; ++i) {
            ctr::SmallVector<int, 8> v;
            for (int j = 0; j < 6; ++j) v.push_back(i + j);
            g_sink += static_cast<std::uint64_t>(v[5]);
        }
        const double sv = ms_since(t0);
        t0 = Clock::now();
        for (int i = 0; i < iters; ++i) {
            std::vector<int> v;
            for (int j = 0; j < 6; ++j) v.push_back(i + j);
            g_sink += static_cast<std::uint64_t>(v[5]);
        }
        const double sd = ms_since(t0);
        std::printf("SmallVector<int,8> vs std::vector (%d short-lived vectors of 6 ints)\n", iters);
        row("create, fill, destroy", sv, sd);
        std::printf("\n");
    }

    {
        const std::size_t n = 1000000;
        ctr::Arena arena(1 << 20);
        auto t0 = Clock::now();
        for (int round = 0; round < 5; ++round) {
            for (std::size_t i = 0; i < n; ++i) {
                Node* p = static_cast<Node*>(arena.allocate(sizeof(Node), alignof(Node)));
                p->a = i;
                g_sink += p->a;
            }
            arena.reset();
        }
        const double ar = ms_since(t0);
        t0 = Clock::now();
        std::vector<Node*> ptrs(n);
        for (int round = 0; round < 5; ++round) {
            for (std::size_t i = 0; i < n; ++i) {
                ptrs[i] = new Node{i, 0};
                g_sink += ptrs[i]->a;
            }
            for (Node* p : ptrs) delete p;
        }
        const double nw = ms_since(t0);
        std::printf("Arena vs new/delete (5 rounds of %zu 16-byte objects)\n", n);
        row("allocate + release", ar, nw);
        std::printf("\n");
    }

    {
        const std::size_t live = 1000;
        const int iters = 5000000;
        std::mt19937 gen(2);
        ctr::ObjectPool<Node> pool;
        std::vector<Node*> slots(live);
        for (auto& p : slots) p = pool.create(Node{1, 2});
        auto t0 = Clock::now();
        for (int i = 0; i < iters; ++i) {
            Node*& p = slots[gen() % live];
            pool.destroy(p);
            p = pool.create(Node{static_cast<std::uint64_t>(i), 0});
            g_sink += p->a;
        }
        const double po = ms_since(t0);
        for (Node* p : slots) pool.destroy(p);

        std::vector<Node*> slots2(live);
        for (auto& p : slots2) p = new Node{1, 2};
        gen.seed(2);
        t0 = Clock::now();
        for (int i = 0; i < iters; ++i) {
            Node*& p = slots2[gen() % live];
            delete p;
            p = new Node{static_cast<std::uint64_t>(i), 0};
            g_sink += p->a;
        }
        const double nw = ms_since(t0);
        for (Node* p : slots2) delete p;
        std::printf("ObjectPool vs new/delete (%d replace operations, %zu live objects)\n", iters, live);
        row("destroy + create", po, nw);
        std::printf("\n");
    }

    {
        const int iters = 20000000;
        const std::size_t window = 1024;
        ctr::RingBuffer<int> rb(window);
        auto t0 = Clock::now();
        for (int i = 0; i < iters; ++i) {
            rb.push_overwrite(i);
            g_sink += static_cast<std::uint64_t>(rb.front());
        }
        const double rr = ms_since(t0);
        std::deque<int> dq;
        t0 = Clock::now();
        for (int i = 0; i < iters; ++i) {
            dq.push_back(i);
            if (dq.size() > window) dq.pop_front();
            g_sink += static_cast<std::uint64_t>(dq.front());
        }
        const double dd = ms_since(t0);
        std::printf("RingBuffer vs std::deque (%d sliding-window pushes, window %zu)\n", iters, window);
        row("push + drop oldest", rr, dd);
        std::printf("\n");
    }

    std::printf("checksum %llu\n", static_cast<unsigned long long>(g_sink));
    return 0;
}
