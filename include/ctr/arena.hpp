#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <vector>

namespace ctr {

// Bump allocator: allocation is a pointer increment and everything is released at once
// by reset() or destruction. Individual deallocation is not supported.
class Arena {
public:
    explicit Arena(std::size_t chunk_size = 64 * 1024)
        : chunk_size_(chunk_size), cur_(nullptr), end_(nullptr), used_(0), reserved_(0) {
        if (chunk_size == 0) throw std::invalid_argument("Arena chunk size must be positive");
    }

    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;

    ~Arena() {
        for (const Chunk& c : chunks_) ::operator delete(c.mem);
    }

    // `align` must be a power of two. Never returns nullptr; throws std::bad_alloc.
    void* allocate(std::size_t bytes, std::size_t align) {
        if (align == 0 || (align & (align - 1)) != 0) throw std::invalid_argument("bad alignment");
        if (bytes == 0) bytes = 1;
        if (void* p = bump(bytes, align)) return p;

        const std::size_t need = bytes + align;  // slack so any alignment fits
        if (need < bytes) throw std::bad_alloc();
        const std::size_t size = need > chunk_size_ ? need : chunk_size_;
        chunks_.reserve(chunks_.size() + 1);
        char* mem = static_cast<char*>(::operator new(size));
        chunks_.push_back(Chunk{mem, size});
        cur_ = mem;
        end_ = mem + size;
        reserved_ += size;
        return bump(bytes, align);
    }

    // Frees every chunk except the first and makes its space reusable.
    void reset() {
        for (std::size_t i = 1; i < chunks_.size(); ++i) ::operator delete(chunks_[i].mem);
        if (chunks_.size() > 1) chunks_.resize(1);
        used_ = 0;
        if (chunks_.empty()) {
            cur_ = end_ = nullptr;
            reserved_ = 0;
        } else {
            cur_ = chunks_[0].mem;
            end_ = cur_ + chunks_[0].size;
            reserved_ = chunks_[0].size;
        }
    }

    std::size_t bytes_used() const noexcept { return used_; }  // handed out, excluding padding
    std::size_t bytes_reserved() const noexcept { return reserved_; }
    std::size_t num_chunks() const noexcept { return chunks_.size(); }

private:
    struct Chunk {
        char* mem;
        std::size_t size;
    };

    void* bump(std::size_t bytes, std::size_t align) {
        if (!cur_) return nullptr;
        const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(cur_);
        const std::size_t pad = ((addr + align - 1) & ~(static_cast<std::uintptr_t>(align) - 1)) - addr;
        const std::size_t room = static_cast<std::size_t>(end_ - cur_);
        if (pad > room || bytes > room - pad) return nullptr;
        char* p = cur_ + pad;
        cur_ = p + bytes;
        used_ += bytes;
        return p;
    }

    std::size_t chunk_size_;
    std::vector<Chunk> chunks_;
    char* cur_;
    char* end_;
    std::size_t used_;
    std::size_t reserved_;
};

// STL-compatible allocator backed by an Arena. deallocate() is a no-op, so containers
// that grow repeatedly (e.g. vector) leave their old buffers in the arena until reset.
template <class T>
class ArenaAllocator {
public:
    using value_type = T;

    explicit ArenaAllocator(Arena& arena) noexcept : arena_(&arena) {}
    template <class U>
    ArenaAllocator(const ArenaAllocator<U>& other) noexcept : arena_(other.arena()) {}

    T* allocate(std::size_t n) {
        if (n > static_cast<std::size_t>(-1) / sizeof(T)) throw std::bad_alloc();
        return static_cast<T*>(arena_->allocate(n * sizeof(T), alignof(T)));
    }
    void deallocate(T*, std::size_t) noexcept {}

    Arena* arena() const noexcept { return arena_; }

private:
    Arena* arena_;
};

template <class T, class U>
bool operator==(const ArenaAllocator<T>& a, const ArenaAllocator<U>& b) noexcept {
    return a.arena() == b.arena();
}
template <class T, class U>
bool operator!=(const ArenaAllocator<T>& a, const ArenaAllocator<U>& b) noexcept {
    return !(a == b);
}

}  // namespace ctr
