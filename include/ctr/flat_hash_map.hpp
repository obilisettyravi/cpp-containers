#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace ctr {

// Open-addressing hash map using Robin Hood hashing with backward-shift deletion:
// all entries live in one array, probe lengths stay short and even, and erasing leaves
// no tombstones. Iterators and references are invalidated by insert and erase.
//
// K and V should be nothrow move constructible and swappable; a throwing move during
// insertion or rehash can leave the table inconsistent. Do not modify `first` through an
// iterator, since that would break the table.
template <class K, class V, class Hash = std::hash<K>, class Eq = std::equal_to<K>>
class FlatHashMap {
public:
    using key_type = K;
    using mapped_type = V;
    using value_type = std::pair<K, V>;
    using size_type = std::size_t;

private:
    struct Slot {
        std::uint32_t dist;  // 0 = empty, otherwise probe distance from the home slot + 1
        typename std::aligned_storage<sizeof(value_type), alignof(value_type)>::type storage;
        value_type* ptr() { return reinterpret_cast<value_type*>(&storage); }
        const value_type* ptr() const { return reinterpret_cast<const value_type*>(&storage); }
    };

    template <bool Const>
    class Iter {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = typename FlatHashMap::value_type;
        using difference_type = std::ptrdiff_t;
        using pointer = typename std::conditional<Const, const value_type*, value_type*>::type;
        using reference = typename std::conditional<Const, const value_type&, value_type&>::type;

        Iter() : cur_(nullptr), end_(nullptr) {}

        template <bool C = Const, typename = typename std::enable_if<C>::type>
        Iter(const Iter<false>& o) : cur_(o.cur_), end_(o.end_) {}

        reference operator*() const { return *cur_->ptr(); }
        pointer operator->() const { return cur_->ptr(); }
        Iter& operator++() {
            ++cur_;
            skip_empty();
            return *this;
        }
        Iter operator++(int) {
            Iter t = *this;
            ++*this;
            return t;
        }
        bool operator==(const Iter& o) const { return cur_ == o.cur_; }
        bool operator!=(const Iter& o) const { return cur_ != o.cur_; }

    private:
        using slot_ptr = typename std::conditional<Const, const Slot*, Slot*>::type;
        Iter(slot_ptr cur, slot_ptr end) : cur_(cur), end_(end) { skip_empty(); }
        void skip_empty() {
            while (cur_ != end_ && cur_->dist == 0) ++cur_;
        }

        slot_ptr cur_;
        slot_ptr end_;
        template <bool>
        friend class Iter;
        friend class FlatHashMap;
    };

public:
    using iterator = Iter<false>;
    using const_iterator = Iter<true>;

    FlatHashMap() : slots_(nullptr), cap_(0), size_(0) {}

    FlatHashMap(const FlatHashMap& o) : FlatHashMap() {
        reserve(o.size_);
        for (const value_type& kv : o) insert(kv.first, kv.second);
    }

    FlatHashMap(FlatHashMap&& o) noexcept : slots_(o.slots_), cap_(o.cap_), size_(o.size_) {
        o.slots_ = nullptr;
        o.cap_ = o.size_ = 0;
    }

    FlatHashMap& operator=(const FlatHashMap& o) {
        if (this != &o) {
            FlatHashMap copy(o);
            *this = std::move(copy);
        }
        return *this;
    }

    FlatHashMap& operator=(FlatHashMap&& o) noexcept {
        if (this != &o) {
            clear();
            delete[] slots_;
            slots_ = o.slots_;
            cap_ = o.cap_;
            size_ = o.size_;
            o.slots_ = nullptr;
            o.cap_ = o.size_ = 0;
        }
        return *this;
    }

    ~FlatHashMap() {
        clear();
        delete[] slots_;
    }

    size_type size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }
    size_type bucket_count() const noexcept { return cap_; }
    double load_factor() const noexcept { return cap_ ? static_cast<double>(size_) / cap_ : 0.0; }

    iterator begin() { return iterator(slots_, slots_ + cap_); }
    iterator end() { return iterator(slots_ + cap_, slots_ + cap_); }
    const_iterator begin() const { return const_iterator(slots_, slots_ + cap_); }
    const_iterator end() const { return const_iterator(slots_ + cap_, slots_ + cap_); }

    // Inserts if the key is absent; returns the entry and whether an insertion happened.
    std::pair<iterator, bool> insert(K key, V value) {
        if (Slot* s = find_slot(key)) return {iterator(s, slots_ + cap_), false};
        if ((size_ + 1) * 5 > cap_ * 4) rehash(cap_ ? cap_ * 2 : 8);  // keep load factor <= 0.8
        Slot* where = insert_new(value_type(std::move(key), std::move(value)));
        ++size_;
        return {iterator(where, slots_ + cap_), true};
    }

    V& operator[](const K& key) {
        if (Slot* s = find_slot(key)) return s->ptr()->second;
        return insert(key, V()).first->second;
    }

    V& at(const K& key) {
        Slot* s = find_slot(key);
        if (!s) throw std::out_of_range("FlatHashMap::at");
        return s->ptr()->second;
    }
    const V& at(const K& key) const {
        const Slot* s = find_slot(key);
        if (!s) throw std::out_of_range("FlatHashMap::at");
        return s->ptr()->second;
    }

    iterator find(const K& key) {
        Slot* s = find_slot(key);
        return s ? iterator(s, slots_ + cap_) : end();
    }
    const_iterator find(const K& key) const {
        const Slot* s = find_slot(key);
        return s ? const_iterator(s, slots_ + cap_) : end();
    }

    bool contains(const K& key) const { return find_slot(key) != nullptr; }

    bool erase(const K& key) {
        Slot* s = find_slot(key);
        if (!s) return false;
        erase_at(static_cast<size_type>(s - slots_));
        --size_;
        return true;
    }

    void clear() noexcept {
        for (size_type i = 0; i < cap_; ++i) {
            if (slots_[i].dist != 0) {
                slots_[i].ptr()->~value_type();
                slots_[i].dist = 0;
            }
        }
        size_ = 0;
    }

    void reserve(size_type count) {
        size_type n = cap_ ? cap_ : 8;
        while (count * 5 > n * 4) n *= 2;
        if (n > cap_) rehash(n);
    }

private:
    static std::uint64_t mix(std::uint64_t x) {  // splitmix64 finalizer; std::hash<int> is the identity
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ULL;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebULL;
        x ^= x >> 31;
        return x;
    }

    size_type home(const K& key) const {
        return static_cast<size_type>(mix(static_cast<std::uint64_t>(hash_(key)))) & (cap_ - 1);
    }

    Slot* find_slot(const K& key) const {
        if (size_ == 0) return nullptr;
        size_type i = home(key);
        std::uint32_t d = 1;
        for (;;) {
            Slot& s = slots_[i];
            // An entry closer to home than we are means our key would have displaced it.
            if (s.dist < d) return nullptr;
            if (s.dist == d && eq_(s.ptr()->first, key)) return &s;
            i = (i + 1) & (cap_ - 1);
            ++d;
        }
    }

    // Inserts a key known to be absent into a table with free space; returns where `v` landed.
    Slot* insert_new(value_type v) {
        size_type i = home(v.first);
        std::uint32_t d = 1;
        Slot* result = nullptr;
        for (;;) {
            Slot& s = slots_[i];
            if (s.dist == 0) {
                ::new (static_cast<void*>(&s.storage)) value_type(std::move(v));
                s.dist = d;
                return result ? result : &s;
            }
            if (s.dist < d) {  // steal from the rich: swap and keep placing the evicted entry
                std::swap(v, *s.ptr());
                std::swap(d, s.dist);
                if (!result) result = &s;
            }
            i = (i + 1) & (cap_ - 1);
            ++d;
        }
    }

    void erase_at(size_type i) {
        slots_[i].ptr()->~value_type();
        for (;;) {
            const size_type next = (i + 1) & (cap_ - 1);
            Slot& n = slots_[next];
            if (n.dist <= 1) {  // empty or already at its home slot: the chain ends here
                slots_[i].dist = 0;
                return;
            }
            ::new (static_cast<void*>(&slots_[i].storage)) value_type(std::move(*n.ptr()));
            n.ptr()->~value_type();
            slots_[i].dist = n.dist - 1;
            i = next;
        }
    }

    void rehash(size_type new_cap) {
        Slot* old = slots_;
        const size_type old_cap = cap_;
        slots_ = new Slot[new_cap]();
        cap_ = new_cap;
        for (size_type i = 0; i < old_cap; ++i) {
            if (old[i].dist != 0) {
                insert_new(std::move(*old[i].ptr()));
                old[i].ptr()->~value_type();
            }
        }
        delete[] old;
    }

    Slot* slots_;
    size_type cap_;  // always zero or a power of two
    size_type size_;
    Hash hash_;
    Eq eq_;
};

}  // namespace ctr
