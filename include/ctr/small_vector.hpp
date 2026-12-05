#pragma once

#include <cstddef>
#include <iterator>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace ctr {

// Vector that stores up to N elements inside the object itself and only touches the
// heap when it grows beyond that. Growth gives the strong exception guarantee when
// T's move constructor is noexcept or T is copyable.
template <class T, std::size_t N>
class SmallVector {
    static_assert(N > 0, "N must be positive");
    static_assert(alignof(T) <= alignof(std::max_align_t), "over-aligned types are not supported");

public:
    using value_type = T;
    using size_type = std::size_t;
    using iterator = T*;
    using const_iterator = const T*;

    SmallVector() noexcept : data_(inline_data()), size_(0), cap_(N) {}

    SmallVector(const SmallVector& other) : SmallVector() {
        reserve(other.size_);
        for (size_type i = 0; i < other.size_; ++i) emplace_back(other.data_[i]);
    }

    SmallVector(SmallVector&& other) noexcept(std::is_nothrow_move_constructible<T>::value)
        : SmallVector() {
        take(std::move(other));
    }

    SmallVector& operator=(const SmallVector& other) {
        if (this != &other) {
            SmallVector copy(other);
            *this = std::move(copy);
        }
        return *this;
    }

    SmallVector& operator=(SmallVector&& other) noexcept(std::is_nothrow_move_constructible<T>::value) {
        if (this != &other) {
            release();
            take(std::move(other));
        }
        return *this;
    }

    ~SmallVector() { release(); }

    size_type size() const noexcept { return size_; }
    size_type capacity() const noexcept { return cap_; }
    bool empty() const noexcept { return size_ == 0; }
    bool on_heap() const noexcept { return data_ != inline_data(); }

    T* data() noexcept { return data_; }
    const T* data() const noexcept { return data_; }
    iterator begin() noexcept { return data_; }
    iterator end() noexcept { return data_ + size_; }
    const_iterator begin() const noexcept { return data_; }
    const_iterator end() const noexcept { return data_ + size_; }

    T& operator[](size_type i) { return data_[i]; }
    const T& operator[](size_type i) const { return data_[i]; }
    T& at(size_type i) {
        if (i >= size_) throw std::out_of_range("SmallVector::at");
        return data_[i];
    }
    const T& at(size_type i) const {
        if (i >= size_) throw std::out_of_range("SmallVector::at");
        return data_[i];
    }
    T& front() { return data_[0]; }
    T& back() { return data_[size_ - 1]; }
    const T& front() const { return data_[0]; }
    const T& back() const { return data_[size_ - 1]; }

    void push_back(const T& v) { emplace_back(v); }
    void push_back(T&& v) { emplace_back(std::move(v)); }

    template <class... Args>
    T& emplace_back(Args&&... args) {
        if (size_ == cap_) {
            emplace_grow(std::forward<Args>(args)...);
        } else {
            ::new (static_cast<void*>(data_ + size_)) T(std::forward<Args>(args)...);
            ++size_;
        }
        return data_[size_ - 1];
    }

    void pop_back() {
        --size_;
        data_[size_].~T();
    }

    void clear() noexcept {
        while (size_ > 0) pop_back();
    }

    void reserve(size_type n) {
        if (n <= cap_) return;
        T* fresh = allocate(n);
        relocate_into(fresh, n, false);
    }

private:
    T* inline_data() noexcept { return reinterpret_cast<T*>(&inline_[0]); }
    const T* inline_data() const noexcept { return reinterpret_cast<const T*>(&inline_[0]); }

    static T* allocate(size_type n) {
        if (n > static_cast<size_type>(-1) / sizeof(T)) throw std::bad_alloc();
        return static_cast<T*>(::operator new(n * sizeof(T)));
    }

    // Destroys all elements, frees heap storage, and returns to the empty inline state.
    void release() noexcept {
        clear();
        if (on_heap()) ::operator delete(data_);
        data_ = inline_data();
        cap_ = N;
    }

    // Precondition: *this is empty and inline.
    void take(SmallVector&& other) noexcept(std::is_nothrow_move_constructible<T>::value) {
        if (other.on_heap()) {
            data_ = other.data_;
            size_ = other.size_;
            cap_ = other.cap_;
            other.data_ = other.inline_data();
            other.size_ = 0;
            other.cap_ = N;
        } else {
            for (size_type i = 0; i < other.size_; ++i) emplace_back(std::move(other.data_[i]));
            other.clear();
        }
    }

    // Builds the new element in fresh storage first, so args may alias existing elements.
    template <class... Args>
    void emplace_grow(Args&&... args) {
        if (cap_ > static_cast<size_type>(-1) / 2) throw std::length_error("SmallVector too large");
        const size_type new_cap = cap_ * 2;
        T* fresh = allocate(new_cap);
        try {
            ::new (static_cast<void*>(fresh + size_)) T(std::forward<Args>(args)...);
        } catch (...) {
            ::operator delete(fresh);
            throw;
        }
        relocate_into(fresh, new_cap, true);
    }

    // Moves (or copies, if moving may throw) existing elements into `fresh` and adopts it.
    // `has_new` means fresh[size_] already holds a newly constructed element.
    void relocate_into(T* fresh, size_type new_cap, bool has_new) {
        size_type i = 0;
        try {
            for (; i < size_; ++i) ::new (static_cast<void*>(fresh + i)) T(std::move_if_noexcept(data_[i]));
        } catch (...) {
            while (i > 0) fresh[--i].~T();
            if (has_new) fresh[size_].~T();
            ::operator delete(fresh);
            throw;
        }
        for (size_type j = 0; j < size_; ++j) data_[j].~T();
        if (on_heap()) ::operator delete(data_);
        data_ = fresh;
        cap_ = new_cap;
        if (has_new) ++size_;
    }

    T* data_;
    size_type size_;
    size_type cap_;
    typename std::aligned_storage<sizeof(T), alignof(T)>::type inline_[N];
};

}  // namespace ctr
