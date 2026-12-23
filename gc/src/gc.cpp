#include <gc/gc.hpp>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#ifdef URGC_MEMORY_BENCH
#include "memory_layout.hpp"
#endif

namespace gc::detail {
struct Slot {
    union {
        Node* owner;
        Slot* next_free = nullptr;
    };
    std::atomic<Node*> target{nullptr};
};

struct Block {
    std::uint8_t count;
    Block* next = nullptr;
    Slot slots[1];
};

constexpr std::size_t batch_size = 32;

// Central bins are protected by the registry mutex. The worker batches
// recycled cells privately until the end of a sweep.
class Pool {
#ifdef URGC_MEMORY_BENCH
    friend MemoryLayout memory_layout(std::size_t, std::size_t);
#endif
    static constexpr std::size_t unit = 16, limit = 512;
    struct Cell { Cell* next; };
    struct Bin {
        Cell* head = nullptr;
        Cell* tail = nullptr;
        void push(void* p) noexcept {
            head = ::new (p) Cell{head};
            if (!tail) tail = head;
        }
    };
    using Bins = std::array<Bin, limit / unit>;
    std::array<Cell*, limit / unit> ready{};
    struct Range {
        std::byte* next = nullptr;
        std::size_t remaining = 0;
        std::byte* take(std::size_t stride) noexcept {
            auto* cell = next;
            next += stride;
            --remaining;
            return cell;
        }
    };
    std::array<Range, limit / unit> fresh{};
    Bins pending{};
    struct Slab {
        Slab* previous;
        std::byte padding[unit - sizeof(Slab*)];
        alignas(unit) std::byte data[64 * 1024 - unit];
    };
    Slab* slabs = nullptr;

public:
    struct Cache {
        std::array<Cell*, limit / unit> bins{};
        std::array<Range, limit / unit> ranges{};
        void* take(std::size_t bytes, std::size_t alignment) noexcept {
            if (bytes > limit || alignment > unit) return nullptr;
            const auto index = (bytes - 1) / unit;
            if (ranges[index].remaining) return ranges[index].take((index + 1) * unit);
            auto& head = bins[index];
            return head ? std::exchange(head, head->next) : nullptr;
        }
    };
    ~Pool() {
        while (slabs) {
            auto* p = slabs;
            slabs = p->previous;
            delete p;
        }
    }
    void* refill(Cache& cache, std::size_t bytes, std::size_t alignment) {
        if (bytes > limit || alignment > unit)
            return ::operator new(bytes, std::align_val_t{std::max(alignment, unit)});
        const auto index = (bytes - 1) / unit;
        auto& bin = ready[index];
        if (!bin) {
            const auto stride = (index + 1) * unit;
            auto& source = fresh[index];
            if (!source.remaining) {
                auto* slab = new Slab;
                slab->previous = slabs;
                slabs = slab;
                source = {slab->data, sizeof(slab->data) / stride};
            }
            // Leave untouched pages for the allocating thread to initialize.
            const auto count = std::min(batch_size, source.remaining);
            auto& range = cache.ranges[index];
            range = {source.next, count};
            source.next += stride * count;
            source.remaining -= count;
            return range.take(stride);
        }
        auto* first = bin;
        auto* last = first;
        for (std::size_t i = 1; i < batch_size && last->next; ++i)
            last = last->next;
        bin = last->next;
        last->next = nullptr;
        cache.bins[index] = first->next;
        return first;
    }
    void reclaim(Cache& cache) noexcept {
        for (std::size_t i = 0; i < ready.size(); ++i) {
            auto& range = cache.ranges[i];
            while (range.remaining)
                ready[i] = ::new (range.take((i + 1) * unit)) Cell{ready[i]};
            auto* head = cache.bins[i];
            if (!head) continue;
            auto* tail = head;
            while (tail->next) tail = tail->next;
            tail->next = ready[i];
            ready[i] = head;
            cache.bins[i] = nullptr;
        }
    }
    void recycle(void* p, std::size_t bytes, std::size_t alignment) noexcept {
        if (bytes > limit || alignment > unit)
            ::operator delete(p, std::align_val_t{std::max(alignment, unit)});
        else pending[(bytes - 1) / unit].push(p);
    }
    void publish() noexcept {
        for (std::size_t i = 0; i < pending.size(); ++i) {
            auto& batch = pending[i];
            if (!batch.head) continue;
            batch.tail->next = ready[i];
            ready[i] = batch.head;
            batch = {};
        }
    }
};

struct Gate {
    std::atomic_flag busy{};
    void lock() noexcept {
        while (busy.test_and_set(std::memory_order_acquire)) {
            while (busy.test(std::memory_order_relaxed)) std::this_thread::yield();
        }
    }
    void unlock() noexcept { busy.clear(std::memory_order_release); }
};

struct Node {
    State& heap;
    void* const object;
    void (*destroy)(void*) noexcept = nullptr;
    // The collector can drop membership only by atomically observing zero
    // pins. A concurrent increment either prevents removal or sees no bit.
    static constexpr std::size_t listed = SIZE_MAX / 2 + 1;
    std::atomic_size_t roots{listed | 1};
    std::size_t root_count() const noexcept {
        return roots.load(std::memory_order_relaxed) & ~listed;
    }
    Node* next_root = nullptr;
    Node *next = nullptr, *gray_next = nullptr;
    std::atomic_uint64_t marked;
    Block* blocks = nullptr;
    Slot* free = nullptr;
    std::size_t returned = 0;
    const std::uint32_t bytes, alignment;
    Gate gate;
    std::atomic<unsigned char> claimed{0};
    std::array<Slot, 2> local;

    Node(State& h, void* p, std::size_t size, std::size_t align, std::uint64_t epoch)
        : heap(h), object(p), marked(epoch), bytes(static_cast<std::uint32_t>(size)),
          alignment(static_cast<std::uint32_t>(align)) {}
    // The constructor alone advances this cursor until finish(). Later
    // callers serialize on gate. Scanners only read the atomic targets.
    Slot* claim_inline() noexcept {
        const auto i = claimed.load(std::memory_order_relaxed);
        if (i == local.size()) return nullptr;
        local[i].owner = this;
        claimed.store(static_cast<unsigned char>(i + 1), std::memory_order_relaxed);
        return &local[i];
    }
    std::size_t slot_count() const noexcept {
        return slot_capacity() - local.size() + claimed.load(std::memory_order_relaxed) - returned;
    }
    std::size_t slot_capacity() const noexcept {
        std::size_t result = local.size();
        for (auto* block = blocks; block; block = block->next) result += block->count;
        return result;
    }
    ~Node() {
        if (slot_count()) std::terminate(); // a Ref was moved out of its owner
        while (blocks) {
            Block* b = blocks;
            blocks = b->next;
            delete b;
        }
    }
    void add(Slot* slots, std::size_t count) noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            slots[i].next_free = free;
            free = &slots[i];
        }
        returned += count;
    }
};

static_assert(alignof(Node) >= 2 && alignof(Slot) >= 2, "Ref needs a free low bit");

struct Local {
    const std::uint64_t heap_id;
    Gate gate;
    Pool::Cache cache;
    Node *first = nullptr, *last = nullptr;
    std::size_t count = 0;

    explicit Local(std::uint64_t id) : heap_id(id) {}

    // Pending nodes are already listed logically. Build both lists here
    // so publishing the batch only changes the endpoints.
    void push(Node* n) noexcept {
        n->next = n->next_root = first;
        if (!first) last = n;
        first = n;
        ++count;
    }
};

class State {
public:
    static inline std::atomic_uint64_t next_id{1};
    const std::uint64_t id = next_id.fetch_add(1, std::memory_order_relaxed);
    std::vector<std::shared_ptr<Local>> locals;
    std::mutex mutex;
    Pool pool;
    std::atomic_uint64_t phase{0};
    std::condition_variable wake;
    Node *all = nullptr, *roots = nullptr, *gray = nullptr;
    Stats stats;
    std::uint64_t epoch = 0, requested = 0, completed = 0;
    bool marking = false, stopping = false;
    const std::chrono::milliseconds interval;
    std::thread worker;

    explicit State(std::chrono::milliseconds period)
        : interval(period), worker([this] { run(); }) {}

    Local& local() {
        // TLS retains only the last cache, never the heap. A heap address
        // can be reused while a thread still has the old cache.
        static thread_local std::shared_ptr<Local> current;
        if (!current || current->heap_id != id) {
            std::lock_guard lock(mutex);
            for (auto& entry : locals) {
                if (entry.use_count() == 1) {
                    current = entry;
                    return *current;
                }
            }
            locals.push_back(std::make_shared<Local>(id));
            current = locals.back();
        }
        return *current;
    }

    // Lock order is registry, then local. No owner gate is needed here.
    void publish(Local& local) noexcept {
        if (!local.first) return;
        local.last->next = all;
        local.last->next_root = roots;
        all = roots = local.first;
        stats.objects += local.count;
        local.first = local.last = nullptr;
        local.count = 0;
    }
    void flush(bool reclaim) noexcept {
        for (auto& local : locals) {
            std::lock_guard lock(local->gate);
            publish(*local);
            if (reclaim) pool.reclaim(local->cache);
        }
    }

    void link(Node* n) {
        n->next_root = roots;
        roots = n;
    }
    void unlink(Node* n) {
        Node** link = &roots;
        while (*link && *link != n) link = &(*link)->next_root;
        if (*link == n) *link = n->next_root;
        n->next_root = nullptr;
    }

    // Epoch mismatch is white. Gray nodes are queued or being scanned.
    // A scanned node stays black until the next epoch.
    void shade(Node* n) {
        if (n && n->marked != epoch) {
            n->marked = epoch;
            n->gray_next = gray;
            gray = n;
        }
    }
    // Odd phases mark epoch (phase + 1) / 2. Even phases sweep or idle.
    // Callers hold the owner gate through the barrier. If GC starts after
    // this check it must still acquire that gate to scan the published edge.
    void barrier(Node* n) {
        if (!n) return;
        const auto p = phase.load(std::memory_order_acquire);
        if (!(p & 1) || n->marked.load(std::memory_order_relaxed) == (p + 1) / 2) return;
        std::lock_guard lock(mutex);
        if (marking && n->marked != epoch) {
            shade(n);
            ++stats.barrier_marks;
        }
    }
    bool dying(Node* owner) const noexcept {
        const auto p = phase.load(std::memory_order_acquire);
        return !(p & 1) && owner->marked.load(std::memory_order_relaxed) < p / 2;
    }
    void cycle();
    void run();
};

#ifdef URGC_MEMORY_BENCH
MemoryLayout memory_layout(std::size_t size, std::size_t alignment) {
    const auto offset = (sizeof(Node) + alignment - 1) & ~(alignment - 1);
    const auto bytes = offset + size;
    const bool pooled = bytes <= Pool::limit && std::max(alignment, alignof(Node)) <= Pool::unit;
    const auto stride = pooled ? (bytes + Pool::unit - 1) / Pool::unit * Pool::unit : bytes;
    return {sizeof(Node), sizeof(Slot), sizeof(Block), sizeof(Local), sizeof(State),
            stride, sizeof(Pool::Slab), pooled ? sizeof(Pool::Slab::data) / stride : 0};
}
#endif

Node* begin(State& h, std::size_t size, std::size_t alignment) {
    const auto offset = (sizeof(Node) + alignment - 1) & ~(alignment - 1);
    if (size > SIZE_MAX - offset) throw std::bad_alloc();
    alignment = std::max(alignment, alignof(Node));
    const auto bytes = offset + size;
    if (bytes > UINT32_MAX || alignment > UINT32_MAX) throw std::bad_alloc();
    auto& local = h.local();
    std::unique_lock guard(local.gate);
    void* cell = local.cache.take(bytes, alignment);
    if (!cell || local.count == batch_size) {
        guard.unlock();
        std::lock_guard registry(h.mutex);
        guard.lock();
        h.publish(local);
        if (!cell) cell = h.pool.refill(local.cache, bytes, alignment);
    }
    const auto epoch = (h.phase.load(std::memory_order_acquire) + 1) / 2;
    auto* object = static_cast<std::byte*>(cell) + offset;
    auto* n = ::new (cell) Node(h, object, bytes, alignment, epoch);
    local.push(n);
    return n;
}

void finish(Node* n, void (*destroy)(void*) noexcept) noexcept {
    // The construction root cannot be unlinked before this assignment.
    n->destroy = destroy;
}

void* address(Node* n) noexcept { return n->object; }

void retain(Node* n) noexcept {
    // Copying a live root cannot cross zero.
    n->roots.fetch_add(1, std::memory_order_relaxed);
}

void release(Node* n) noexcept {
    // GC acquires the final release when it removes the zero-count entry.
    // The node may be reclaimed immediately after this decrement.
    n->roots.fetch_sub(1, std::memory_order_release);
}

static void check_heap(Node* owner, Node* target) {
    if (target && &owner->heap != &target->heap)
        throw std::invalid_argument("cross-heap reference");
}

Slot* bind(Node* owner, Node* target) {
    check_heap(owner, target);
    const auto* scope = Object::Construction::current;
    const bool constructing = scope && scope->storage == owner->object;
    Block* extra = nullptr;
    std::unique_lock lock(owner->gate);
    if (constructing || owner->destroy) {
        if (auto* s = owner->claim_inline()) {
            s->target.store(target, std::memory_order_relaxed);
            owner->heap.barrier(target);
            return s;
        }
    }
    if (!owner->free) {
        lock.unlock();
        const auto count = owner->blocks ? std::min<std::size_t>(
            static_cast<std::size_t>(owner->blocks->count) * 2, 16) : 4;
        const auto bytes = sizeof(Block) - sizeof(Slot) + count * sizeof(Slot);
        extra = static_cast<Block*>(::operator new(bytes));
        extra->count = static_cast<std::uint8_t>(count);
        extra->next = nullptr;
        for (std::size_t i = 0; i < count; ++i) std::construct_at(&extra->slots[i]);
        lock.lock();
        if (!owner->free) {
            extra->next = owner->blocks;
            owner->blocks = extra;
            owner->add(owner->blocks->slots, count);
            extra = nullptr;
        }
    }
    if (extra) {
        for (std::size_t i = 0; i < extra->count; ++i) std::destroy_at(&extra->slots[i]);
        ::operator delete(extra);
    }
    Slot* s = owner->free;
    owner->free = s->next_free;
    s->owner = owner;
    s->target.store(target, std::memory_order_relaxed);
    --owner->returned;
    owner->heap.barrier(target);
    return s;
}

void unbind(Slot* s) noexcept {
    Node* owner = s->owner;
    std::lock_guard lock(owner->gate);
    s->target.store(nullptr, std::memory_order_relaxed);
    s->next_free = owner->free;
    owner->free = s;
    ++owner->returned;
}

void store(Slot* s, Node* target) {
    if (!s) throw std::logic_error("moved-from Ref");
    Node* owner = s->owner;
    check_heap(owner, target);
    std::lock_guard lock(owner->gate);
    s->target.store(target, std::memory_order_relaxed);
    owner->heap.barrier(target);
}

void transfer(Slot* dst, Slot* src, bool move) {
    if (dst == src) return;
    auto& h = src->owner->heap;
    check_heap(dst->owner, src->owner);
    // Lock owners in address order, always before the heap mutex.
    Node *a = src->owner, *b = dst->owner;
    if (std::less<Node*>{}(b, a)) std::swap(a, b);
    std::lock_guard first(a->gate);
    std::unique_lock second(b->gate, std::defer_lock);
    if (a != b) second.lock();
    if (h.dying(src->owner))
        throw std::logic_error("cannot transfer from a dying object");
    auto* target = src->target.load(std::memory_order_relaxed);
    dst->target.store(target, std::memory_order_relaxed);
    if (move) src->target.store(nullptr, std::memory_order_relaxed);
    h.barrier(target);
}

// A live borrow can be reachable exclusively via member slots, so it may
// need to rejoin the root list even though the node is still alive.
void promote(Node* n) noexcept {
    auto& h = n->heap;
    const auto previous = n->roots.fetch_add(1, std::memory_order_relaxed);
    if (!(previous & Node::listed)) {
        std::lock_guard registry(h.mutex);
        // Different owners can pin the same unlisted target concurrently.
        if (!(n->roots.fetch_or(Node::listed, std::memory_order_relaxed) & Node::listed))
            h.link(n);
        if (h.marking && n->marked != h.epoch) {
            h.shade(n);
            ++h.stats.barrier_marks;
        }
    } else {
        h.barrier(n);
    }
}

Node* pin(Slot* s, bool clear) noexcept {
    Node* owner = s->owner;
    auto& h = owner->heap;
    std::lock_guard lock(owner->gate);
    if (h.dying(owner)) return nullptr;
    Node* n = s->target.load(std::memory_order_relaxed);
    if (!n) return nullptr;
    promote(n);
    if (clear) s->target.store(nullptr, std::memory_order_relaxed);
    return n;
}

void State::cycle() {
    Node* batch;
    Node* cursor;
    {
        std::lock_guard lock(mutex);
        ++epoch;
        marking = true;
        phase.store(2 * epoch - 1, std::memory_order_release);
        // A local allocation either enters this snapshot or observes the
        // new phase via its gate and is born black for this cycle.
        flush(true);
        batch = std::exchange(all, nullptr);
        cursor = roots;
    }
    // Only the worker removes entries. New entries go before the cursor
    // and are born black or shaded by pin(). Bound each registry lock.
    while (cursor) {
        std::lock_guard lock(mutex);
        for (unsigned i = 0; i < 32 && cursor; ++i) {
            auto* n = cursor;
            cursor = n->next_root;
            auto expected = Node::listed;
            if (n->roots.compare_exchange_strong(expected, 0, std::memory_order_acquire,
                                                  std::memory_order_relaxed))
                unlink(n);
            else
                shade(n);
        }
    }
    for (;;) {
        Node* n;
        {
            std::lock_guard lock(mutex);
            if (!gray) {
                marking = false;
                phase.store(2 * epoch, std::memory_order_release);
                break;
            }
            n = gray;
            gray = gray->gray_next;
        }
        // Never acquire an owner gate while holding the registry mutex.
        // Blocks are prepended and never removed until the owner dies.
        auto scan = [this](auto& slots) {
            std::lock_guard registry(mutex);
            for (const auto& s : slots) shade(s.target.load(std::memory_order_relaxed));
        };
        Block* block;
        {
            std::lock_guard guard(n->gate);
            scan(n->local);
            block = n->blocks;
        }
        while (block) {
            std::lock_guard guard(n->gate);
            std::lock_guard registry(mutex);
            for (std::size_t i = 0; i < block->count; ++i)
                shade(block->slots[i].target.load(std::memory_order_relaxed));
            block = block->next;
        }
    }
    // Only the collector touches this detached list. Destructors run
    // outside the mutex, and unlink their own slots without reading targets.
    Node* live = nullptr;
    Node** tail = &live;
    std::size_t freed = 0;
    while (batch) {
        auto* n = batch;
        batch = n->next;
        if (n->marked == epoch) {
            *tail = n;
            tail = &n->next;
        } else {
            if (n->destroy) n->destroy(n->object);
            auto bytes = n->bytes, alignment = n->alignment;
            std::destroy_at(n);
            pool.recycle(n, bytes, alignment);
            ++freed;
        }
    }
    std::lock_guard lock(mutex);
    pool.publish();
    *tail = all;
    all = live;
    stats.objects -= freed;
    stats.reclaimed += freed;
    ++stats.cycles;
}

void State::run() {
    std::unique_lock lock(mutex);
    for (;;) {
        auto pending = [this] { return stopping || requested != completed; };
        if (interval.count() > 0) wake.wait_for(lock, interval, pending);
        else wake.wait(lock, pending);
        const auto ticket = requested;
        const bool last = stopping;
        lock.unlock();
        cycle();
        lock.lock();
        completed = ticket;
        wake.notify_all();
        if (last) {
                flush(true);
            if (all) std::terminate(); // Heap must outlive its roots
            return;
        }
    }
}
} // namespace gc::detail

namespace gc {
thread_local Object::Construction* Object::Construction::current = nullptr;

Object::Construction::Construction(detail::Node* n, const void* p, std::size_t bytes) noexcept
    : node(n), storage(p), size(bytes), previous(std::exchange(current, this)) {}

Object::Construction::~Construction() { current = previous; }

detail::Node* Object::Construction::claim(Object* base) {
    // A preceding base constructor may run arbitrary code before Object().
    // Only a base inside this allocation may consume the pending binding.
    if (!current || !current->node ||
        reinterpret_cast<std::uintptr_t>(base) - reinterpret_cast<std::uintptr_t>(current->storage)
            > current->size - sizeof(Object)) {
        throw std::logic_error("managed objects must be constructed by Heap::make");
    }
    return std::exchange(current->node, nullptr);
}

Object::Object() : node_(Construction::claim(this)) {}

detail::Slot* Object::bind_empty() const {
    const auto* scope = Construction::current;
    if (scope && scope->storage == node_->object) {
        if (auto* slot = node_->claim_inline()) return slot;
    }
    return detail::bind(node_, nullptr);
}

std::size_t Object::slot_capacity() const {
    std::lock_guard lock(node_->gate);
    return node_->slot_capacity();
}
std::size_t Object::slot_count() const {
    std::lock_guard lock(node_->gate);
    return node_->slot_count();
}
std::size_t Object::root_count() const noexcept {
    return node_->root_count();
}

Heap::Heap(std::chrono::milliseconds interval)
    : state_(std::make_unique<detail::State>(interval)) {}

Heap::~Heap() {
    {
        std::lock_guard lock(state_->mutex);
        state_->stopping = true;
        state_->wake.notify_all();
    }
    state_->worker.join();
}

void Heap::collect() {
    auto& h = *state_;
    if (std::this_thread::get_id() == h.worker.get_id())
        throw std::logic_error("recursive collect");
    std::unique_lock lock(h.mutex);
    const auto ticket = ++h.requested;
    h.wake.notify_all();
    h.wake.wait(lock, [&] { return h.completed >= ticket; });
}

Stats Heap::stats() const {
    std::lock_guard lock(state_->mutex);
    state_->flush(false);
    // Keep bookkeeping off the pin/release paths. Dormant entries do not
    // contribute to the number of objects with active roots.
    Stats result = state_->stats;
    for (auto* n = state_->roots; n; n = n->next_root)
        if (n->root_count()) ++result.roots;
    return result;
}

Heap& default_heap() {
    static Heap heap;
    return heap;
}
} // namespace gc

