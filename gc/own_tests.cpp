#include <gc/own.hpp>

#include <atomic>
#include <cstdlib>
#include <thread>
#include <type_traits>

using gc::Borrow;
using gc::Own;
using gc::UseBorrow;

namespace {
struct Item {
    static inline std::atomic_int alive = 0;
    int value;

    explicit Item(int value) : value(value) { ++alive; }
    ~Item() { --alive; }
};

void check(bool value) {
    if (!value) std::abort();
}

void immediate_release() {
    auto owner = gc::make_own<Item>(7);
    check(owner && owner->value == 7);
    check(Item::alive == 1);
    owner.reset();
    check(Item::alive == 0);
}

void deferred_release() {
    auto owner = gc::make_own<Item>(9);
    auto borrow = owner.borrow();
    auto use = borrow.lock();
    check(use && use->value == 9);

    owner.reset();
    check(Item::alive == 1);
    check(!borrow.lock());
    check(use->value == 9);

    use.reset();
    check(Item::alive == 0);
    check(!borrow.lock());
}

void release_from_another_thread() {
    auto owner = gc::make_own<Item>(11);
    auto borrow = owner.borrow();
    auto use = borrow.lock();

    std::thread releaser([owner = std::move(owner)]() mutable { owner.reset(); });
    releaser.join();

    check(Item::alive == 1);
    use.reset();
    check(Item::alive == 0);
}
} // namespace

static_assert(!std::is_copy_constructible_v<Own<Item>>);
static_assert(std::is_move_constructible_v<Own<Item>>);
static_assert(!std::is_copy_constructible_v<UseBorrow<Item>>);
static_assert(std::is_copy_constructible_v<Borrow<Item>>);

int main() {
    immediate_release();
    deferred_release();
    release_from_another_thread();
    return Item::alive == 0 ? 0 : 1;
}
