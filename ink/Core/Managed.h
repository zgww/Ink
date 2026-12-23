#pragma once
#include <gc/gc.hpp>
#include <functional>

using gc::Ref;

class GuiObject : public gc::Object {
public:
    virtual ~GuiObject() = default;
};

template<class T>
Ref<T> pinRef(T* value) {
    return Ref<T>::from_borrowed(value);
}

// Shared lists are GC objects so callers can retain a snapshot independently.
template<class T>
class RefList : public GuiObject {
    gc::GcList<T> entries{this};
public:
    int size() const { return static_cast<int>(entries.size()); }
    Ref<T> at(int i) const { return entries.get(i); }
    T* get(int i) const { return at(i).get(); }
    int indexOf(T* value) const {
        for (int i = 0; i < size(); ++i)
            if (get(i) == value) return i;
        return -1;
    }
    bool include(T* value) const { return indexOf(value) >= 0; }
    void push(const Ref<T>& value) { entries.push_back(value); }
    void push(T* value) { push(pinRef(value)); }
    void push_once(T* value) { if (!include(value)) push(value); }
    void insert_at(int i, T* value) { entries.insert(i, pinRef(value)); }
    void remove_at(int i) { entries.erase(i); }
    void remove(T* value) { remove_at(indexOf(value)); }
    void clear() { entries.clear(); }
};

template<class Signature> class Closure;

template<class R, class... Args>
class Closure<R(Args...)> : public GuiObject {
public:
    virtual R invoke(Args... args) = 0;
};

// Keep the lambda inline so Ref copies can bind to this closure, including
// captures that would otherwise live in a std::function heap allocation.
template<class F>
auto CLOSURE(const F& fn) {
    using Signature = decltype(std::function(fn));
    return [&]<class R, class... A>(std::type_identity<std::function<R(A...)>>) -> Ref<Closure<R(A...)>> {
        struct Callback final : Closure<R(A...)> {
            std::decay_t<F> call;

            explicit Callback(const std::decay_t<F>& f)
                : call(this->copyCaptures(&call, f)) {}

            R invoke(A... args) override {
                auto alive = pinRef(this);
                return std::invoke(call, std::forward<A>(args)...);
            }
        };
        return gc::make<Callback>(fn);
    }(std::type_identity<Signature>{});
}

template<class T>
bool operator==(const Ref<T>& a, std::nullptr_t) { return !a; }
template<class T, class U>
bool operator==(const Ref<T>& a, U* b) { return a.get() == b; }
template<class T, class U>
bool operator==(const Ref<T>& a, const Ref<U>& b) { return a.get() == b.get(); }
