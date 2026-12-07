// Runs a scenario many times and checks that the heap does not grow: after a warm-up, the number of live blocks must be the same
// after every round (the allocation counter of tests/AllocCounter.hpp with live blocks on: the program is linked with
// -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free). Under a sanitizer the counters are off (the allocator is
// not ours): the rounds still run, LeakSanitizer and the use-after-free checks do the work. No standard library: ct and C only.
#pragma once

#define IGUI_ALLOC_COUNTER_LIVE 1
#include "AllocCounter.hpp"
#include "RetainedHarness.hpp"

namespace rh
{

inline bool sanitized()
{
#if defined(__SANITIZE_ADDRESS__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

// rounds under a sanitizer are cut by this factor (the sanitizers make a round many times slower)
inline int sanitizedRounds(int rounds)
{
    return sanitized() ? (rounds > 60 ? 60 : rounds) : rounds;
}

inline long long liveBlocks()
{
    return gLiveBlocks;
}

// fn(round) is one round; returns whether the heap stayed flat.
template<class F>
bool leakRounds(const char* name, int rounds, F fn, int warmup = 12)
{
    rounds = sanitizedRounds(rounds);
    printf("%s (%d rounds)\n", name, rounds);
    for (int i = 0; i < warmup; ++i) fn(i);
    long long base = 0;
    size_t baseBytes = 0;
    bool measured = false, flat = true;
    for (int i = warmup; i < rounds; ++i)
    {
        fn(i);
        if (sanitized()) continue;
        if (!measured)
        {
            base = gLiveBlocks;
            baseBytes = heapInUseBytes();
            measured = true;
            continue;
        }
        if (gLiveBlocks != base && flat)
        {
            flat = false;
            printf("    round %d: %lld live blocks, %lld after the warm-up (%zu bytes now, %zu then)\n", i, gLiveBlocks, base,
                    heapInUseBytes(), baseBytes);
        }
    }
    if (measured && heapInUseBytes() > baseBytes + 64u * 1024u)
    {
        flat = false;
        printf("    %zu bytes in use at the end, %zu after the warm-up\n", heapInUseBytes(), baseBytes);
    }
    check(flat, (String(name) + ": the heap is flat over the rounds").c_str());
    return flat;
}

} // namespace rh
