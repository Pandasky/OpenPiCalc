#pragma once

#include <cstddef>
#include <limits>
#include <new>

namespace openpicalc::ui {
// Only the worksheet's retained data uses this allocator. The platform can
// choose where to place it without changing global new or the Giac heap.
#ifdef OPENPICALC_UI_STORAGE
void* allocate_storage(std::size_t bytes);
void free_storage(void* p) noexcept;
#else
inline void* allocate_storage(std::size_t bytes) { return ::operator new(bytes); }
inline void free_storage(void* p) noexcept { ::operator delete(p); }
#endif

template<class T>
struct StorageAllocator {
    using value_type=T;
    StorageAllocator() noexcept = default;
    template<class U> StorageAllocator(const StorageAllocator<U>&) noexcept {}
    T* allocate(std::size_t n) {
        if (n>std::numeric_limits<std::size_t>::max()/sizeof(T)) throw std::bad_alloc();
        return static_cast<T*>(allocate_storage(n*sizeof(T)));
    }
    void deallocate(T* p, std::size_t) noexcept { free_storage(p); }
    template<class U> bool operator==(const StorageAllocator<U>&) const noexcept { return true; }
    template<class U> bool operator!=(const StorageAllocator<U>&) const noexcept { return false; }
};
}
