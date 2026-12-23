#pragma once

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace gc {

namespace detail {
struct Control;

struct Allocation {
    Control* control;
    void* object;
};

Allocation allocate(std::size_t size, std::size_t alignment);
void abandon(Control*) noexcept;
void initialize(Control*, void*, void (*)(void*) noexcept) noexcept;
void* owner_object(Control*) noexcept;
void release_owner(Control*) noexcept;
void retain_weak(Control*) noexcept;
void release_weak(Control*) noexcept;
bool begin_borrow(Control*, void*& object) noexcept;
void end_borrow(Control*) noexcept;
} // namespace detail

template<class T>
class Own;

template<class T>
class Borrow;

template<class T>
class UseBorrow {
    detail::Control* control_ = nullptr;
    T* object_ = nullptr;

    UseBorrow(detail::Control* control, T* object) noexcept
        : control_(control), object_(object) {}

    template<class>
    friend class Borrow;

public:
    UseBorrow() noexcept = default;
    UseBorrow(const UseBorrow&) = delete;
    UseBorrow& operator=(const UseBorrow&) = delete;

    UseBorrow(UseBorrow&& other) noexcept
        : control_(std::exchange(other.control_, nullptr)),
          object_(std::exchange(other.object_, nullptr)) {}

    UseBorrow& operator=(UseBorrow&& other) noexcept {
        if (this != &other) {
            reset();
            control_ = std::exchange(other.control_, nullptr);
            object_ = std::exchange(other.object_, nullptr);
        }
        return *this;
    }

    ~UseBorrow() { reset(); }

    void reset() noexcept {
        if (auto* control = std::exchange(control_, nullptr)) {
            object_ = nullptr;
            detail::end_borrow(control);
        }
    }

    T* get() const noexcept { return object_; }
    T* operator->() const noexcept { return object_; }
    T& operator*() const noexcept { return *object_; }
    explicit operator bool() const noexcept { return object_ != nullptr; }
};

template<class T>
class Borrow {
    detail::Control* control_ = nullptr;

    explicit Borrow(detail::Control* control, bool retain) noexcept
        : control_(control) {
        if (retain && control_) detail::retain_weak(control_);
    }

    template<class>
    friend class Own;

public:
    Borrow() noexcept = default;

    Borrow(const Borrow& other) noexcept
        : Borrow(other.control_, true) {}

    Borrow& operator=(const Borrow& other) noexcept {
        if (this != &other) {
            Borrow copy(other);
            swap(copy);
        }
        return *this;
    }

    Borrow(Borrow&& other) noexcept
        : control_(std::exchange(other.control_, nullptr)) {}

    Borrow& operator=(Borrow&& other) noexcept {
        if (this != &other) {
            reset();
            control_ = std::exchange(other.control_, nullptr);
        }
        return *this;
    }

    ~Borrow() { reset(); }

    void swap(Borrow& other) noexcept {
        std::swap(control_, other.control_);
    }

    void reset() noexcept {
        if (auto* control = std::exchange(control_, nullptr))
            detail::release_weak(control);
    }

    [[nodiscard]] UseBorrow<T> lock() const noexcept {
        if (!control_) return {};

        void* object = nullptr;
        if (!detail::begin_borrow(control_, object)) return {};
        return UseBorrow<T>(control_, static_cast<T*>(object));
    }

    explicit operator bool() const noexcept { return control_ != nullptr; }
};

template<class T>
class Own {
    detail::Control* control_ = nullptr;

    struct Adopt {};
    Own(Adopt, detail::Control* control) noexcept : control_(control) {}

    template<class U, class... Args>
    friend Own<U> make_own(Args&&...);

public:
    Own() noexcept = default;
    Own(const Own&) = delete;
    Own& operator=(const Own&) = delete;

    Own(Own&& other) noexcept
        : control_(std::exchange(other.control_, nullptr)) {}

    Own& operator=(Own&& other) noexcept {
        if (this != &other) {
            reset();
            control_ = std::exchange(other.control_, nullptr);
        }
        return *this;
    }

    ~Own() { reset(); }

    void reset() noexcept {
        if (auto* control = std::exchange(control_, nullptr))
            detail::release_owner(control);
    }

    T* get() const noexcept {
        return control_ ? static_cast<T*>(detail::owner_object(control_)) : nullptr;
    }

    T* operator->() const noexcept { return get(); }
    T& operator*() const noexcept { return *get(); }
    explicit operator bool() const noexcept { return get() != nullptr; }

    [[nodiscard]] Borrow<T> borrow() const noexcept {
        if (!control_) return {};
        return Borrow<T>(control_, true);
    }
};

template<class T, class... Args>
Own<T> make_own(Args&&... args) {
    static_assert(std::is_nothrow_destructible_v<T>,
                  "Own requires a non-throwing destructor");

    auto allocation = detail::allocate(sizeof(T), alignof(T));
    try {
        std::construct_at(static_cast<T*>(allocation.object),
                          std::forward<Args>(args)...);
    } catch (...) {
        detail::abandon(allocation.control);
        throw;
    }

    detail::initialize(allocation.control, allocation.object, [](void* object) noexcept {
        std::destroy_at(static_cast<T*>(object));
    });

    return Own<T>(typename Own<T>::Adopt{}, allocation.control);
}

} // namespace gc

