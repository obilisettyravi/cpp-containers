#pragma once

#include <cstddef>
#include <new>
#include <stdexcept>
#include <utility>

namespace ctr {

// Fixed-capacity FIFO queue over one contiguous allocation. Elements are constructed
// in place with placement new, so T does not need to be default-constructible.
template <class T>
class RingBuffer {
public:
    explicit RingBuffer(std::size_t capacity) : buf_(nullptr), cap_(capacity), head_(0), size_(0) {
        if (capacity == 0) throw std::invalid_argument("RingBuffer capacity must be positive");
        if (capacity > static_cast<std::size_t>(-1) / sizeof(T)) throw std::bad_alloc();
        buf_ = static_cast<T*>(::operator new(capacity * sizeof(T)));
    }

    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    RingBuffer(RingBuffer&& o) noexcept : buf_(o.buf_), cap_(o.cap_), head_(o.head_), size_(o.size_) {
        o.reset_empty();
    }

    RingBuffer& operator=(RingBuffer&& o) noexcept {
        if (this != &o) {
            destroy_all();
            buf_ = o.buf_;
            cap_ = o.cap_;
            head_ = o.head_;
            size_ = o.size_;
            o.reset_empty();
        }
        return *this;
    }

    ~RingBuffer() { destroy_all(); }

    std::size_t size() const noexcept { return size_; }
    std::size_t capacity() const noexcept { return cap_; }
    bool empty() const noexcept { return size_ == 0; }
    bool full() const noexcept { return size_ == cap_; }

    // Returns false, leaving the buffer unchanged, if it is full.
    bool try_push(const T& v) { return try_emplace(v); }
    bool try_push(T&& v) { return try_emplace(std::move(v)); }

    template <class... Args>
    bool try_emplace(Args&&... args) {
        if (full()) return false;
        ::new (static_cast<void*>(buf_ + physical(size_))) T(std::forward<Args>(args)...);
        ++size_;
        return true;
    }

    // Always succeeds; when full, the oldest element is dropped first.
    void push_overwrite(T v) {
        if (full()) pop_front();
        try_emplace(std::move(v));
    }

    void pop_front() {
        buf_[head_].~T();
        head_ = (head_ + 1 == cap_) ? 0 : head_ + 1;
        --size_;
    }

    T& front() { return buf_[head_]; }
    const T& front() const { return buf_[head_]; }
    T& back() { return buf_[physical(size_ - 1)]; }
    const T& back() const { return buf_[physical(size_ - 1)]; }

    // Index 0 is the oldest element.
    T& operator[](std::size_t i) { return buf_[physical(i)]; }
    const T& operator[](std::size_t i) const { return buf_[physical(i)]; }
    T& at(std::size_t i) {
        if (i >= size_) throw std::out_of_range("RingBuffer::at");
        return buf_[physical(i)];
    }

    void clear() noexcept {
        while (size_ > 0) pop_front();
        head_ = 0;
    }

private:
    std::size_t physical(std::size_t logical) const {
        const std::size_t idx = head_ + logical;
        return idx >= cap_ ? idx - cap_ : idx;
    }

    void destroy_all() noexcept {
        clear();
        ::operator delete(buf_);
    }

    void reset_empty() noexcept {
        buf_ = nullptr;
        cap_ = head_ = size_ = 0;
    }

    T* buf_;
    std::size_t cap_;
    std::size_t head_;
    std::size_t size_;
};

}  // namespace ctr
