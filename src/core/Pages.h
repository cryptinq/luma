#pragma once
#include <atomic>
#include <cstddef>
#include <memory>
#include <new>
#include <vector>
#if defined (__linux__)
 #include <sys/mman.h>
#endif

namespace houle
{
// Tables, delay lines and rooms come and go with every preset, prepared by one thread and released by another.
// The allocator of Linux keeps such blocks for the thread they came from, full of holes: a session that changes
// sounds for hours would grow. The large ones are therefore taken from the system, and given back to it.
// Windows and macOS already do so.
inline std::atomic<void (*)()> pagesWatch { nullptr }; // the tests count these too: never on the audio thread

template <class T> struct Pages
{
    using value_type = T;
    Pages() = default;
    template <class U> Pages (const Pages<U>&) noexcept {}
    T* allocate (size_t n)
    {
       #if defined (__linux__)
        if (n > size_t (-1) / 2 / sizeof (T)) throw std::bad_alloc();
        if (n * sizeof (T) >= large)
        {
            if (auto* w = pagesWatch.load (std::memory_order_relaxed)) w();
            void* p = mmap (nullptr, n * sizeof (T), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (p == MAP_FAILED) throw std::bad_alloc();
            return static_cast<T*> (p);
        }
       #endif
        return std::allocator<T>().allocate (n);
    }
    void deallocate (T* p, size_t n) noexcept
    {
       #if defined (__linux__)
        if (n * sizeof (T) >= large)
        {
            if (auto* w = pagesWatch.load (std::memory_order_relaxed)) w();
            munmap (p, n * sizeof (T));
            return;
        }
       #endif
        std::allocator<T>().deallocate (p, n);
    }
    template <class U> bool operator== (const Pages<U>&) const noexcept { return true; }
    static constexpr size_t large = 64 * 1024;
};
template <class T> using PagedVector = std::vector<T, Pages<T>>;
}
