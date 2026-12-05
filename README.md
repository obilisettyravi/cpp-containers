# cpp-containers

Header-only C++14 containers and allocators that show memory layout, move semantics, and exception safety. No dependencies.

| Header | Contents |
| :--- | :--- |
| `ctr/flat_hash_map.hpp` | `FlatHashMap`: open-addressing Robin Hood hash map with backward-shift deletion |
| `ctr/small_vector.hpp` | `SmallVector<T, N>`: vector with N inline elements before it touches the heap |
| `ctr/ring_buffer.hpp` | `RingBuffer<T>`: fixed-capacity FIFO over one allocation |
| `ctr/arena.hpp` | `Arena` bump allocator and an STL-compatible `ArenaAllocator<T>` |
| `ctr/object_pool.hpp` | `ObjectPool<T>`: fixed-size pool with an intrusive free list |

```cpp
#include "ctr/flat_hash_map.hpp"
#include "ctr/small_vector.hpp"
#include "ctr/arena.hpp"

ctr::FlatHashMap<std::string, int> counts;
++counts["apple"];

ctr::SmallVector<int, 8> v;          // no heap allocation until the 9th element
v.push_back(1);

ctr::Arena arena;
std::vector<int, ctr::ArenaAllocator<int>> av{ctr::ArenaAllocator<int>(arena)};
```

## Build and test

```
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/bench_containers
```

Options: `-DCTR_SANITIZE=ON` (ASan and UBSan on GCC/Clang), `-DCTR_BUILD_BENCH=OFF`, `-DCTR_BUILD_TESTS=OFF`. CI runs GCC and Clang, with and without sanitizers. Tests use a small built-in harness (`tests/minitest.hpp`).

## Verification

- **Model-based tests:** 20,000 to 100,000 seeded random operations are compared against `std::vector`, `std::deque`, and `std::unordered_map`.
- **Adversarial hashing:** `FlatHashMap` is also run with a hash that collapses all keys into 3 values, to stress displacement and backward-shift deletion.
- **Lifetime accounting:** a `Tracked` type counts live instances, so tests fail on leaks or double destruction in every container.
- **Exception safety:** a copy-only type that throws mid-reallocation checks that `SmallVector` growth leaves the container unchanged; `ObjectPool` is checked to recover from a throwing constructor.
- **Aliasing and move-only types:** `push_back(v[0])` across reallocation, `std::unique_ptr` elements and values, self-assignment, moved-from objects.
- **Alignment:** arena allocations are checked at 8 and 64 byte alignment with a deliberately misaligned bump pointer.

## Results

Single run, GCC 5.1.0 `-O2` on a Windows dev machine (MinGW). Ratio above 1 means this library is faster.

| Benchmark | Ours | Standard | Ratio |
| :--- | ---: | ---: | ---: |
| `FlatHashMap` vs `unordered_map`, insert 1M keys | 125 ms | 357 ms | 2.9x |
| find 1M keys (all present) | 29 ms | 51 ms | 1.7x |
| erase 500k keys | 27 ms | 148 ms | 5.6x |
| `SmallVector<int,8>` vs `vector`, 2M short-lived vectors | 12 ms | 498 ms | 41x |
| `Arena` vs `new`/`delete`, 5M 16-byte objects | 41 ms | 364 ms | 8.8x |
| `ObjectPool` vs `new`/`delete`, 5M replace operations | 28 ms | 450 ms | 16x |
| `RingBuffer` vs `deque`, 20M sliding-window pushes | 54 ms | 57 ms | 1.06x |

How to read these numbers:

- **The allocator ratios are inflated.** This MinGW runtime has a slow `malloc`, so anything that avoids it looks dramatic. Expect smaller gaps on glibc or a modern Windows toolchain.
- **The `SmallVector` figure is the least reliable.** The loop is simple enough for the optimizer to simplify heavily, while `std::vector` pays about four allocations per iteration. Treat it as "avoiding the heap helps a lot for tiny vectors", not as a precise multiplier.
- **`RingBuffer` is roughly on par with `deque`,** which is already efficient for this pattern. Its advantage is a hard memory bound, not speed.
- **Only the hash map comparison measures algorithmic work** rather than allocator overhead.

## Design decisions

- **Robin Hood with backward-shift deletion.** Probe distances stay short and uniform, and erasing leaves no tombstones, so lookups do not degrade after many deletes. The load factor is capped at 0.8.
- **Hash mixing.** `std::hash<int>` is the identity in common libraries, which is poor with power-of-two masking, so every hash goes through a splitmix64 finalizer.
- **Placement new on raw storage** throughout, so element types need not be default-constructible and the lifetime of every object is explicit.
- **`SmallVector` builds the new element before relocating old ones,** so an argument that aliases an existing element stays valid; relocation uses `move_if_noexcept` for the strong guarantee.
- **Arena `deallocate` is a no-op.** That is what makes it fast; the cost is that growing containers keep their old buffers until `reset()`.

## Limitations

- `FlatHashMap` expects nothrow-movable keys and values; a throwing move during insert or rehash can leave the table inconsistent. Iterators and references are invalidated by insert and erase, and it has no `erase(iterator)`.
- No custom allocator support in the containers themselves.
- `ObjectPool` does not destroy objects still alive at pool destruction, and neither `ObjectPool` nor `SmallVector` supports over-aligned types.
- `ArenaAllocator` is not usable with `std::list` on GCC 5.1's libstdc++, which still requires the pre-C++11 allocator interface; `vector` and `map` work. Newer libraries use `allocator_traits` and should be fine, but this has not been verified here.
- Not thread-safe.
- Verified with GCC 5.1 only so far; the CI matrix covers newer GCC and Clang.
