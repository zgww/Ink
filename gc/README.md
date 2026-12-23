# gc

独立的内存管理库。公开命名空间为 `gc`，包含可达性 GC 的 `Heap`、`Ref`、`GcList`、`GcMap`，以及独占所有权和借用句柄 `gc::Own`、`gc::Borrow`。

默认堆可以通过 `gc::default_heap()` 获取。需要隔离回收域时仍可显式构造 `gc::Heap`。

```cpp
#include <gc/gc.hpp>

gc::Heap& heap = gc::default_heap();
auto object = heap.make<MyObject>();

auto object2 = gc::make<MyObject>();
auto owner = gc::make_own<MyObject>();
```

`Own` 使用独占所有权，`Borrow` 可以在对象仍由 `Own` 持有时临时获取可用借用。`Borrow::lock()` 返回的借用对象结束后会释放借用计数。
