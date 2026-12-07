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

// fn(round) is one round; returns whether the heap stayed flat. What the program keeps alive for a moment (a tooltip, a deferred
// delete, a cache that is dropped after a while) makes the count of live blocks jump between a few values from one round to the
// next; a leak raises the lowest value that the rounds come back to. So the count is compared by its minimum over the first and
// over the last third of the rounds, and the bytes at the end against the bytes after the warm-up.
template<class F>
bool leakRoundsQuiet(const char* name, int rounds, F fn, int warmup = 12)
{
    rounds = sanitizedRounds(rounds);
    printf("%s (%d rounds)\n", name, rounds);
    for (int i = 0; i < warmup; ++i) fn(i);
    const int measuredRounds = rounds - warmup;
    const int third = measuredRounds / 3;
    long long firstMin = -1, lastMin = -1;
    size_t baseBytes = 0;
    bool measured = false, flat = true;
    for (int i = warmup; i < rounds; ++i)
    {
        fn(i);
        if (sanitized()) continue;
        if (!measured)
        {
            baseBytes = heapInUseBytes();
            measured = true;
        }
        const int k = i - warmup;
        if (k < third && (firstMin < 0 || gLiveBlocks < firstMin)) firstMin = gLiveBlocks;
        if (k >= measuredRounds - third && (lastMin < 0 || gLiveBlocks < lastMin)) lastMin = gLiveBlocks;
    }
    if (measured && third > 0 && lastMin > firstMin)
    {
        flat = false;
        printf("    %lld live blocks at the lowest in the last third of the rounds, %lld in the first\n", lastMin, firstMin);
    }
    if (measured && heapInUseBytes() > baseBytes + 64u * 1024u)
    {
        flat = false;
        printf("    %zu bytes in use at the end, %zu after the warm-up\n", heapInUseBytes(), baseBytes);
    }
    return flat;
}

template<class F>
bool leakRounds(const char* name, int rounds, F fn, int warmup = 12)
{
    const bool flat = leakRoundsQuiet(name, rounds, fn, warmup);
    check(flat, (String(name) + ": the heap is flat over the rounds").c_str());
    return flat;
}

} // namespace rh
