#include "AudioThread.h"
#include "core/Pages.h"
#include <atomic>
#include <cstdlib>
#include <new>
#if defined(__linux__) && ! defined(__SANITIZE_ADDRESS__) && ! defined(__SANITIZE_THREAD__)
 #define HOULE_HOOK_LIBC 1
 #include <dlfcn.h>
 #include <pthread.h>
#endif

static thread_local int depth = 0;
static std::atomic<int> count { 0 };
static void note() noexcept { if (depth > 0) count.fetch_add (1, std::memory_order_relaxed); }

AudioThreadScope::AudioThreadScope() { ++depth; }
AudioThreadScope::~AudioThreadScope() { --depth; }
static const bool watched = [] { houle::pagesWatch = note; return true; }(); // what goes straight to the system
int AudioThreadScope::violations() { return count.load(); }

#if HOULE_HOOK_LIBC
// glibc: every allocation goes through these, C++ or not.
extern "C"
{
void* __libc_malloc (size_t); void* __libc_calloc (size_t, size_t); void* __libc_realloc (void*, size_t); void __libc_free (void*);
void* malloc (size_t n) { note(); return __libc_malloc (n); }
void* calloc (size_t a, size_t b) { note(); return __libc_calloc (a, b); }
void* realloc (void* p, size_t n) { note(); return __libc_realloc (p, n); }
void free (void* p) { if (p) note(); __libc_free (p); }
int pthread_mutex_lock (pthread_mutex_t* m)
{
    static const auto real = reinterpret_cast<int (*) (pthread_mutex_t*)> (dlsym (RTLD_NEXT, "pthread_mutex_lock"));
    note();
    return real (m);
}
}
#else
void* operator new (size_t n) { note(); if (void* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (size_t n) { return operator new (n); }
void* operator new (size_t n, const std::nothrow_t&) noexcept { note(); return std::malloc (n ? n : 1); }
void* operator new[] (size_t n, const std::nothrow_t&) noexcept { note(); return std::malloc (n ? n : 1); }
void operator delete (void* p) noexcept { if (p) note(); std::free (p); }
void operator delete[] (void* p) noexcept { operator delete (p); }
void operator delete (void* p, size_t) noexcept { operator delete (p); }
void operator delete[] (void* p, size_t) noexcept { operator delete (p); }
#endif
