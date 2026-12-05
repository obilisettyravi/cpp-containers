#pragma once

#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

namespace ctr {

// Fixed-size object pool with an intrusive free list: create() and destroy() are a few
// pointer operations and freed slots are reused immediately. Memory is returned only when
// the pool is destroyed. The pool does NOT destroy objects still alive at that point, so
// callers must destroy() everything they create().
template <class T, std::size_t BlockSize = 256>
class ObjectPool {
    static_assert(BlockSize > 0, "BlockSize must be positive");
    static_assert(alignof(T) <= alignof(std::max_align_t), "over-aligned types are not supported");

    union Slot {
        Slot* next;
        typename std::aligned_storage<sizeof(T), alignof(T)>::type storage;
    };

public:
    ObjectPool() : free_(nullptr), live_(0) {}
    ObjectPool(const ObjectPool&) = delete;
    ObjectPool& operator=(const ObjectPool&) = delete;

    ~ObjectPool() {
        for (Slot* block : blocks_) delete[] block;
    }

    template <class... Args>
    T* create(Args&&... args) {
        if (!free_) add_block();
        Slot* slot = free_;
        free_ = slot->next;
        T* obj;
        try {
            obj = ::new (static_cast<void*>(&slot->storage)) T(std::forward<Args>(args)...);
        } catch (...) {
            slot->next = free_;
            free_ = slot;
            throw;
        }
        ++live_;
        return obj;
    }

    void destroy(T* obj) noexcept {
        obj->~T();
        Slot* slot = reinterpret_cast<Slot*>(obj);
        slot->next = free_;
        free_ = slot;
        --live_;
    }

    std::size_t live() const noexcept { return live_; }
    std::size_t capacity() const noexcept { return blocks_.size() * BlockSize; }

private:
    void add_block() {
        blocks_.reserve(blocks_.size() + 1);
        Slot* block = new Slot[BlockSize];
        blocks_.push_back(block);
        for (std::size_t i = BlockSize; i-- > 0;) {  // ascending addresses come out first
            block[i].next = free_;
            free_ = &block[i];
        }
    }

    std::vector<Slot*> blocks_;
    Slot* free_;
    std::size_t live_;
};

}  // namespace ctr
