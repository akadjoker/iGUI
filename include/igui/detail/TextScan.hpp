#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ig
{
namespace detail
{

// What two versions of a text have in common: `head` bytes at the start and `tail` at the end, that do not overlap in either.
inline void commonEnds(const char* a, size_t na, const char* b, size_t nb, size_t& head, size_t& tail)
{
    const size_t most = na < nb ? na : nb;
    head = 0;
    tail = 0;
    while (head + 256 <= most && memcmp(a + head, b + head, 256) == 0) head += 256;
    while (head < most && a[head] == b[head]) ++head;
    const size_t left = most - head;
    while (tail + 256 <= left && memcmp(a + na - tail - 256, b + nb - tail - 256, 256) == 0) tail += 256;
    while (tail < left && a[na - 1 - tail] == b[nb - 1 - tail]) ++tail;
}

inline bool continuationByte(char c)
{
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

// 8 ASCII letters in a row (`p` has as many bytes to read).
inline bool ascii8(const char* p)
{
    uint64_t w;
    memcpy(&w, p, 8);
    return (w & 0x8080808080808080ull) == 0;
}

// The letters one pass of a text looks for: the others are stepped over without a test for each.
struct CharSet
{
    bool has[256] = {};
    explicit CharSet(const char* letters)
    {
        for (; *letters; ++letters) has[static_cast<unsigned char>(*letters)] = true;
    }
    size_t next(const char* p, size_t at, size_t end) const
    {
        while (at < end && !has[static_cast<unsigned char>(p[at])]) ++at;
        return at;
    }
};

inline bool allAscii(const char* p, size_t size)
{
    size_t i = 0;
    while (size - i >= 8 && ascii8(p + i)) i += 8;
    while (i < size && static_cast<unsigned char>(p[i]) < 0x80) ++i;
    return i == size;
}

// The bytes of a text that start a letter.
inline int countLetters(const char* p, size_t size)
{
    int count = 0;
    size_t i = 0;
    while (i < size)
    {
        if (size - i >= 8 && ascii8(p + i))
        {
            i += 8;
            count += 8;
            continue;
        }
        if (!continuationByte(p[i++])) ++count;
    }
    return count;
}

} // namespace detail
} // namespace ig
