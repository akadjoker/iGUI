#pragma once
#include <cstddef>
#include <cstdint>
#include <igui/detail/Grapheme.hpp>
#include <igui/widgets/String.hpp>

namespace ig
{
namespace retained
{
// ── UTF-8 helpers (inline) ──────────────────────────────────────────────
// A byte that does not start a complete sequence counts as one character, as
// the font decoder draws it; the string's terminator ends any sequence.
inline int utf8CharLen(const char* p)
{
    const unsigned char c = static_cast<unsigned char>(*p);
    int len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0)
        len = 3;
    else if ((c & 0xF8) == 0xF0)
        len = 4;
    for (int i = 1; i < len; ++i)
        if ((static_cast<unsigned char>(p[i]) & 0xC0) != 0x80) return 1;
    return len;
}

inline uint32_t utf8Decode(const char* p, int& len)
{
    const unsigned char* s = reinterpret_cast<const unsigned char*>(p);
    len = utf8CharLen(p);
    switch (len)
    {
        case 2:
            return static_cast<uint32_t>(((s[0] & 0x1F) << 6) | (s[1] & 0x3F));
        case 3:
            return static_cast<uint32_t>(
                    ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F));
        case 4:
            return static_cast<uint32_t>(((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) |
                                         ((s[2] & 0x3F) << 6) | (s[3] & 0x3F));
        default:
            return s[0] < 0x80 ? s[0] : 0xFFFDu;
    }
}

// 32 ASCII letters in a row (`p` has as many bytes to read).
inline bool utf8AsciiRun(const char* p)
{
    uint64_t w[4];
    memcpy(w, p, 32);
    return ((w[0] | w[1] | w[2] | w[3]) & 0x8080808080808080ull) == 0;
}

inline int utf8Length(const char* text, size_t size)
{
    int count = 0;
    const char* p = text;
    const char* end = p + size;
    while (p < end)
    {
        if (end - p >= 32 && utf8AsciiRun(p))
        {
            p += 32;
            count += 32;
            continue;
        }
        p += utf8CharLen(p);
        ++count;
    }
    return count;
}

inline int utf8Length(const String& s)
{
    return utf8Length(s.c_str(), s.size());
}

inline size_t utf8ByteOffset(const String& s, int cpIndex)
{
    const char* p = s.c_str();
    const char* end = p + s.size();
    int i = 0;
    while (i < cpIndex && p < end)
    {
        if (cpIndex - i >= 32 && end - p >= 32 && utf8AsciiRun(p))
        {
            p += 32;
            i += 32;
            continue;
        }
        p += utf8CharLen(p);
        ++i;
    }
    return static_cast<size_t>(p - s.c_str());
}

// The offsets step by grapheme cluster: a letter with its combining marks, an emoji with its
// modifiers or joined parts, and a flag are one step.
inline size_t utf8PrevOffset(const String& s, size_t byte)
{
    return ig::detail::graphemePrevious(s, byte);
}

inline size_t utf8NextOffset(const String& s, size_t byte)
{
    return ig::detail::graphemeNext(s, byte);
}

// The same steps for a cursor counted in code points.
inline int utf8GraphemeStep(const String& s, int cpIndex, bool forward)
{
    const size_t byte = utf8ByteOffset(s, cpIndex);
    const size_t target = forward ? utf8NextOffset(s, byte) : utf8PrevOffset(s, byte);
    int count = 0;
    const char* p = s.c_str() + (forward ? byte : target);
    const char* end = s.c_str() + (forward ? target : byte);
    while (p < end)
    {
        p += utf8CharLen(p);
        ++count;
    }
    const int from = byte == s.size() ? utf8Length(s) : (cpIndex > 0 ? cpIndex : 0);
    return forward ? from + count : from - count;
}

inline String utf8Substr(const String& s, int cpStart, int cpEnd)
{
    size_t byteStart = utf8ByteOffset(s, cpStart);
    size_t byteEnd = utf8ByteOffset(s, cpEnd);
    return s.substr(byteStart, byteEnd - byteStart);
}

} // namespace retained
} // namespace ig
