// Counts the heap allocations of a program: ct allocates with malloc, the rest with operator new, and
// both are counted. Included by one file of a program linked with
//   -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc
// (the wrapped malloc is __wrap_malloc below; the real one is __real_malloc). No standard library.
// gTraceAllocs makes every allocation print its call stack (backtrace_symbols_fd, one block each).
#pragma once

#include <execinfo.h>
#include <malloc.h>
#include <stdlib.h>
#include <unistd.h>

extern "C" void* __real_malloc(size_t);
extern "C" void* __real_calloc(size_t, size_t);
extern "C" void* __real_realloc(void*, size_t);

// Live blocks: with IGUI_ALLOC_COUNTER_LIVE defined before the include, and -Wl,--wrap=free too, gLiveBlocks is the number of
// blocks handed out and not freed (meaningful only where operator new is replaced below, so not under a sanitizer).
#ifdef IGUI_ALLOC_COUNTER_LIVE
extern "C" void __real_free(void*);
static long long gLiveBlocks = 0;
extern "C" void __wrap_free(void* p)
{
    if (p) --gLiveBlocks;
    __real_free(p);
}
#define IGUI_ALLOC_LIVE_UP(p) ((p) ? ++gLiveBlocks : 0)
#else
#define IGUI_ALLOC_LIVE_UP(p) 0
#endif

static unsigned long long gAllocs = 0;
static bool gTraceAllocs = false; // --trace-allocs: where the allocations of one idle frame come from

// Bytes in use on the heap now (all arenas); under a sanitizer the allocator is not glibc's and this is 0.
static size_t heapInUseBytes()
{
    const struct mallinfo2 m = mallinfo2();
    return m.uordblks + m.hblkhd;
}

static void traceAlloc()
{
    if (!gTraceAllocs) return;
    gTraceAllocs = false; // backtrace() itself may allocate
    void* frames[14];
    const int n = backtrace(frames, 14);
    backtrace_symbols_fd(frames + 2, n - 2, 2);
    if (write(2, "--\n", 3) < 0) return;
    gTraceAllocs = true;
}

extern "C" void* __wrap_malloc(size_t n)
{
    ++gAllocs;
    traceAlloc();
    void* p = __real_malloc(n);
    IGUI_ALLOC_LIVE_UP(p);
    return p;
}
extern "C" void* __wrap_calloc(size_t a, size_t b)
{
    ++gAllocs;
    void* p = __real_calloc(a, b);
    IGUI_ALLOC_LIVE_UP(p);
    return p;
}
extern "C" void* __wrap_realloc(void* p, size_t n)
{
    ++gAllocs;
    traceAlloc();
#ifdef IGUI_ALLOC_COUNTER_LIVE
    if (p && n == 0) --gLiveBlocks;
    void* q = __real_realloc(p, n);
    if (!p && q) ++gLiveBlocks;
    return q;
#else
    return __real_realloc(p, n);
#endif
}
// Under ThreadSanitizer the runtime defines operator new itself (a second definition does not
// link): only the malloc calls are counted there, which is all that ct makes. Under AddressSanitizer
// replacing operator new and delete here, but not the nothrow forms (the standard stable sort asks for its
// buffer with one), frees with free() what the runtime allocated with its operator new, and it aborts
// with alloc-dealloc-mismatch: the runtime's are kept there too.
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
#define IGUI_ALLOC_COUNTER_KEEP_NEW 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
#define IGUI_ALLOC_COUNTER_KEEP_NEW 1
#endif
#endif
#ifndef IGUI_ALLOC_COUNTER_KEEP_NEW
void* operator new(unsigned long n)
{
    ++gAllocs;
    traceAlloc();
    void* p = __real_malloc(n ? n : 1);
    if (!p) abort();
    IGUI_ALLOC_LIVE_UP(p);
    return p;
}
void* operator new[](unsigned long n)
{
    ++gAllocs;
    void* p = __real_malloc(n ? n : 1);
    if (!p) abort();
    IGUI_ALLOC_LIVE_UP(p);
    return p;
}
void operator delete(void* p) noexcept
{
    free(p);
}
void operator delete[](void* p) noexcept
{
    free(p);
}
void operator delete(void* p, unsigned long) noexcept
{
    free(p);
}
void operator delete[](void* p, unsigned long) noexcept
{
    free(p);
}
#endif // IGUI_ALLOC_COUNTER_KEEP_NEW
