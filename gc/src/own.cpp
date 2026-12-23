#include <gc/own.hpp>

#include <algorithm>
#include <cassert>
#include <mutex>
#include <new>
#include <utility>

namespace gc::detail {

struct Control {
    std::mutex mutex;
    void* object = nullptr;
    void (*destroy_object)(void*) noexcept = nullptr;

    void* allocation = nullptr;
    std::size_t allocation_alignment = alignof(Control);

    std::size_t borrow_count = 0;
    std::size_t weak_count = 0;
    bool owner_alive = true;
    bool object_destroying = false;
    bool reclaiming = false;
};

namespace {

std::size_t align_up(std::size_t value, std::size_t alignment) {
    const auto remainder = value % alignment;
    return remainder ? value + alignment - remainder : value;
}

void destroy_control(Control* control) noexcept {
    const auto allocation = control->allocation;
    const auto alignment = control->allocation_alignment;
    std::destroy_at(control);
    ::operator delete(allocation, std::align_val_t{alignment});
}

void destroy_object_and_reclaim(Control* control, void* object,
                                void (*destroy_object)(void*) noexcept) noexcept {
    destroy_object(object);

    bool reclaim = false;
    {
        std::lock_guard lock(control->mutex);
        control->object_destroying = false;

        if (!control->owner_alive && control->borrow_count == 0 &&
            control->weak_count == 0 && !control->reclaiming) {
            control->reclaiming = true;
            reclaim = true;
        }
    }

    if (reclaim) destroy_control(control);
}

void try_reclaim(Control* control) noexcept {
    bool reclaim = false;
    {
        std::lock_guard lock(control->mutex);
        if (!control->owner_alive && !control->object_destroying &&
            !control->object && control->borrow_count == 0 &&
            control->weak_count == 0 && !control->reclaiming) {
            control->reclaiming = true;
            reclaim = true;
        }
    }

    if (reclaim) destroy_control(control);
}

void maybe_destroy_object(Control* control) noexcept {
    void* object = nullptr;
    void (*destroy_object)(void*) noexcept = nullptr;

    {
        std::lock_guard lock(control->mutex);
        if (!control->owner_alive && control->borrow_count == 0 &&
            control->object && !control->object_destroying) {
            control->object_destroying = true;
            object = std::exchange(control->object, nullptr);
            destroy_object = control->destroy_object;
        }
    }

    if (object) {
        destroy_object_and_reclaim(control, object, destroy_object);
    } else {
        try_reclaim(control);
    }
}

} // namespace

Allocation allocate(std::size_t size, std::size_t alignment) {
    const auto allocation_alignment = std::max(alignment, alignof(Control));
    const auto object_offset = align_up(sizeof(Control), alignment);

    if (object_offset > SIZE_MAX - size)
        throw std::bad_alloc();

    const auto total = object_offset + size;
    void* memory = ::operator new(total, std::align_val_t{allocation_alignment});

    auto* control = ::new (memory) Control;
    control->allocation = memory;
    control->allocation_alignment = allocation_alignment;

    auto* object = static_cast<std::byte*>(memory) + object_offset;
    return {control, object};
}

void abandon(Control* control) noexcept {
    destroy_control(control);
}

void initialize(Control* control, void* object,
                void (*destroy_object)(void*) noexcept) noexcept {
    std::lock_guard lock(control->mutex);
    control->object = object;
    control->destroy_object = destroy_object;
}

void* owner_object(Control* control) noexcept {
    // Own is move-only and its handle must not be accessed concurrently with
    // reset(). The normal owner access path therefore needs no synchronization.
    return control->object;
}

void release_owner(Control* control) noexcept {
    {
        std::lock_guard lock(control->mutex);
        if (!control->owner_alive) return;
        control->owner_alive = false;
    }

    maybe_destroy_object(control);
}

void retain_weak(Control* control) noexcept {
    std::lock_guard lock(control->mutex);
    ++control->weak_count;
}

void release_weak(Control* control) noexcept {
    {
        std::lock_guard lock(control->mutex);
        assert(control->weak_count != 0);
        --control->weak_count;
    }

    try_reclaim(control);
}

bool begin_borrow(Control* control, void*& object) noexcept {
    std::lock_guard lock(control->mutex);
    if (!control->owner_alive || !control->object || control->object_destroying)
        return false;

    ++control->borrow_count;
    object = control->object;
    return true;
}

void end_borrow(Control* control) noexcept {
    {
        std::lock_guard lock(control->mutex);
        assert(control->borrow_count != 0);
        --control->borrow_count;
    }

    maybe_destroy_object(control);
}

} // namespace gc::detail

