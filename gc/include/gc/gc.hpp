#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace gc {
class Heap;
template<class T> class Ref;

namespace detail {
struct Node;
struct Slot;
template<class T> class Entry;
class State;
Node* begin(State&, std::size_t size, std::size_t alignment);
void finish(Node*, void (*)(void*) noexcept) noexcept;
void retain(Node*) noexcept;
void promote(Node*) noexcept;
void release(Node*) noexcept;
void* address(Node*) noexcept;
Slot* bind(Node*, Node*);
void unbind(Slot*) noexcept;
void store(Slot*, Node*);
void transfer(Slot* dst, Slot* src, bool move);
Node* pin(Slot*, bool clear = false) noexcept;
} // namespace detail

class Object {
    friend class Heap;
    friend detail::Slot* detail::bind(detail::Node*, detail::Node*);
    template<class> friend class Ref;
    // Each make() publishes one binding, consumed by the Object base only.
    struct Construction {
        detail::Node* node;
        const void* storage;
        std::size_t size;
        Construction* previous;
        static thread_local Construction* current;

        Construction(detail::Node*, const void*, std::size_t) noexcept;
        ~Construction();
        Construction(const Construction&) = delete;
        Construction& operator=(const Construction&) = delete;
        static detail::Node* claim(Object*);
    };
    detail::Node* const node_;
    detail::Slot* bind_empty() const;

    // Only copies into the callable itself become member slots. Temporaries
    // created by a capture's copy constructor must still be ordinary roots.
    struct CaptureScope {
        Object& owner;
        std::uintptr_t begin;
        std::size_t size;
        inline static thread_local CaptureScope* current = nullptr;
        CaptureScope* previous = std::exchange(current, this);
        ~CaptureScope() { current = previous; }
    };
protected:
    Object();
    ~Object() = default;

    template<class F>
    F copyCaptures(F* destination, const F& source) {
        CaptureScope scope{*this, reinterpret_cast<std::uintptr_t>(destination), sizeof(F)};
        // Guaranteed copy elision constructs the callable at its final address.
        return F(source);
    }
public:
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
    std::size_t slot_capacity() const;
    std::size_t slot_count() const;
    std::size_t root_count() const noexcept;
};

// The low bit distinguishes a stable owner slot from a counted root.
// Only constructors select a role. Assignment always preserves it.
template<class T>
class Ref {
    friend class Heap;
    template<class> friend class Ref;
    friend class detail::Entry<T>;
    static constexpr std::uintptr_t member_bit = 1;
    std::uintptr_t bits_ = 0;

    struct Adopt {};
    Ref(Adopt, detail::Node* n) noexcept : bits_(reinterpret_cast<std::uintptr_t>(n)) {}
    bool member() const noexcept { return (bits_ & member_bit) != 0; }
    detail::Slot* slot() const noexcept {
        return reinterpret_cast<detail::Slot*>(bits_ & ~member_bit);
    }
    detail::Node* node() const noexcept { return reinterpret_cast<detail::Node*>(bits_); }
    detail::Node* acquire_root() const noexcept {
        if (member()) return detail::pin(slot());
        if (node()) detail::retain(node());
        return node();
    }
    detail::Slot* bind_to(Object& owner) const {
        if (member()) return detail::bind(owner.node_, load().node());
        return detail::bind(owner.node_, node());
    }
    void write_to(detail::Slot* dst, bool move) const {
        if (member()) detail::transfer(dst, slot(), move);
        else detail::store(dst, node());
    }

    // Keep a member target alive for the full arrow expression, even when
    // another thread replaces the slot. A root already owns its protection.
    class Access {
        detail::Node* target_;
        bool pinned_;
    public:
        explicit Access(const Ref& ref)
            : target_(ref.member() ? detail::pin(ref.slot()) : ref.node()), pinned_(ref.member()) {}
        Access(const Access&) = delete;
        Access& operator=(const Access&) = delete;
        ~Access() { if (pinned_ && target_) detail::release(target_); }
        T* operator->() const noexcept { return static_cast<T*>(detail::address(target_)); }
    };

public:
    Ref() noexcept = default;
    Ref(std::nullptr_t) noexcept {}
    // Promote a live borrow (e.g. this in a callback) while its owner is pinned.
    // Like Ref's converting constructor, this requires an unadjusted base pointer.
    static Ref from_borrowed(T* value) {
        if (!value) return {};
        auto* n = static_cast<Object*>(value)->node_;
        if (detail::address(n) != value)
            throw std::invalid_argument("adjusted base pointer in Ref");
        detail::promote(n);
        return Ref(Adopt{}, n);
    }
    explicit Ref(Object& owner)
        : bits_(reinterpret_cast<std::uintptr_t>(owner.bind_empty()) | member_bit) {}
    explicit Ref(Object& owner, const Ref& value)
        : bits_(reinterpret_cast<std::uintptr_t>(value.bind_to(owner)) | member_bit) {}
    explicit Ref(Object* owner)
        : Ref(owner ? *owner : throw std::invalid_argument("null Ref owner")) {}
    explicit Ref(Object* owner, const Ref& value)
        : Ref(owner ? *owner : throw std::invalid_argument("null Ref owner"), value) {}

    Ref(const Ref& r) {
        auto* scope = Object::CaptureScope::current;
        if (scope && reinterpret_cast<std::uintptr_t>(this) - scope->begin < scope->size) {
            bits_ = reinterpret_cast<std::uintptr_t>(r.bind_to(scope->owner)) | member_bit;
        } else {
            bits_ = reinterpret_cast<std::uintptr_t>(r.acquire_root());
        }
    }
    template<class U, std::enable_if_t<std::is_convertible_v<U*, T*>, int> = 0>
    Ref(const Ref<U>& r) noexcept : Ref(Adopt{}, r.acquire_root()) {}
    Ref(Ref&& r) noexcept {
        if (r.member()) bits_ = reinterpret_cast<std::uintptr_t>(detail::pin(r.slot(), true));
        else bits_ = std::exchange(r.bits_, 0);
    }
    ~Ref() {
        if (member()) detail::unbind(slot());
        else if (node()) detail::release(node());
    }
    Ref& operator=(const Ref& r) {
        if (this == &r) return *this;
        if (member()) r.write_to(slot(), false);
        else {
            Ref copy(r);
            std::swap(bits_, copy.bits_);
        }
        return *this;
    }
    Ref& operator=(Ref&& r) {
        if (this == &r) return *this;
        if (member()) {
            r.write_to(slot(), true);
            if (!r.member()) r.reset();
        } else {
            Ref moved(std::move(r));
            std::swap(bits_, moved.bits_);
        }
        return *this;
    }
    void reset() noexcept {
        if (member()) detail::store(slot(), nullptr);
        else if (auto* old = node()) {
            bits_ = 0;
            detail::release(old);
        }
    }
    [[nodiscard]] Ref load() const noexcept { return Ref(Adopt{}, acquire_root()); }
    explicit operator bool() const noexcept { return get() != nullptr; }
    // Borrow only. Keep a local copy before borrowing a replaceable member.
    T* get() const noexcept {
        if (member()) return load().get();
        return node() ? static_cast<T*>(detail::address(node())) : nullptr;
    }
    Access operator->() const { return Access(*this); }
    T& operator*() const noexcept { return *get(); }
};

// Compatibility for code which explicitly named the old root handle.
template<class T> using Root = Ref<T>;

namespace detail {
// Container relocation transfers the slot itself, never a new root.
template<class T>
class Entry {
    Slot* slot_;
public:
    Entry(Object& owner, const Ref<T>& value) : slot_(value.bind_to(owner)) {}
    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;
    Entry(Entry&& r) noexcept : slot_(std::exchange(r.slot_, nullptr)) {}
    Entry& operator=(Entry&& r) noexcept {
        if (this != &r) {
            if (slot_) unbind(slot_);
            slot_ = std::exchange(r.slot_, nullptr);
        }
        return *this;
    }
    ~Entry() { if (slot_) unbind(slot_); }
    Entry& operator=(const Ref<T>& r) {
        r.write_to(slot_, false);
        return *this;
    }
    Ref<T> load() const { return Ref<T>(typename Ref<T>::Adopt{}, pin(slot_)); }
};
} // namespace detail

// Each entry belongs to the containing object, even after vector relocation.
// Keep slots private: reads pin their target, writes reuse the existing slot.
template<class T>
class GcList {
    Object& owner_;
    std::vector<detail::Entry<T>> entries_;
public:
    explicit GcList(Object& owner) noexcept : owner_(owner) {}
    explicit GcList(Object* owner)
        : GcList(owner ? *owner : throw std::invalid_argument("null GcList owner")) {}
    GcList(const GcList&) = delete;
    GcList& operator=(const GcList&) = delete;

    bool empty() const noexcept { return entries_.empty(); }
    std::size_t size() const noexcept { return entries_.size(); }
    void reserve(std::size_t count) { entries_.reserve(count); }
    void push_back(const Ref<T>& value) { entries_.emplace_back(owner_, value); }
    void insert(std::size_t index, const Ref<T>& value) {
        if (index > size()) throw std::out_of_range("GcList::insert");
        entries_.emplace(entries_.begin() + index, owner_, value);
    }
    void set(std::size_t index, const Ref<T>& value) { entries_.at(index) = value; }
    [[nodiscard]] Ref<T> get(std::size_t index) const {
        return index < size() ? entries_[index].load() : Ref<T>{};
    }
    [[nodiscard]] Ref<T> at(std::size_t index) const { return entries_.at(index).load(); }
    bool erase(std::size_t index) {
        if (index >= size()) return false;
        entries_.erase(entries_.begin() + index);
        return true;
    }
    void clear() noexcept { entries_.clear(); }
    template<class F>
    void for_each(F&& visit) const {
        for (const auto& item : entries_) visit(item.load());
    }
};

template<class Key, class T>
class GcMap {
    Object& owner_;
    std::map<Key, detail::Entry<T>> entries_;
public:
    explicit GcMap(Object& owner) : owner_(owner) {}
    explicit GcMap(Object* owner)
        : GcMap(owner ? *owner : throw std::invalid_argument("null GcMap owner")) {}
    GcMap(const GcMap&) = delete;
    GcMap& operator=(const GcMap&) = delete;

    bool empty() const noexcept { return entries_.empty(); }
    std::size_t size() const noexcept { return entries_.size(); }
    bool contains(const Key& key) const { return entries_.contains(key); }
    void set(const Key& key, const Ref<T>& value) {
        auto [it, inserted] = entries_.try_emplace(key, owner_, value);
        if (!inserted) it->second = value;
    }
    [[nodiscard]] Ref<T> get(const Key& key) const {
        auto it = entries_.find(key);
        return it == entries_.end() ? Ref<T>{} : it->second.load();
    }
    [[nodiscard]] Ref<T> at(const Key& key) const { return entries_.at(key).load(); }
    bool erase(const Key& key) { return entries_.erase(key) != 0; }
    void clear() noexcept { entries_.clear(); }
    template<class F>
    void for_each(F&& visit) const {
        for (const auto& [key, value] : entries_) visit(key, value.load());
    }
};

struct Stats {
    std::uint64_t cycles = 0;
    std::size_t objects = 0;
    std::size_t roots = 0;
    std::size_t reclaimed = 0;
    std::size_t barrier_marks = 0;
};

class Heap {
    std::unique_ptr<detail::State> state_;
public:
    // A zero interval allows deterministic, request-only cycles.
    explicit Heap(std::chrono::milliseconds interval = std::chrono::milliseconds(50));
    ~Heap();
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    template<class T, class... Args>
    Ref<T> make(Args&&... args) {
        static_assert(std::is_convertible_v<T*, Object*> && std::is_nothrow_destructible_v<T>);
        auto* node = detail::begin(*state_, sizeof(T), alignof(T));
        Ref<T> guard(typename Ref<T>::Adopt{}, node);
        auto* object = static_cast<T*>(detail::address(node));
        Object::Construction scope(node, object, sizeof(T));
        std::construct_at(object, std::forward<Args>(args)...);
        detail::finish(node, [](void* p) noexcept {
            std::destroy_at(static_cast<T*>(p));
        });
        return guard;
    }
    void collect();
    Stats stats() const;
};

// Process-wide heap for applications that do not need separate collection domains.
Heap& default_heap();

template<class T, class... Args>
Ref<T> make(Args&&... args) {
    return default_heap().make<T>(std::forward<Args>(args)...);
}
} // namespace gc
