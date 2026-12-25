#pragma once

#include <ct/string.hpp>
#include <stddef.h>
#include <stdint.h>

namespace ig
{
namespace detail
{

inline uint32_t graphemeDecode(const char* p, const char* end, int& length)
{
    const unsigned char* s = reinterpret_cast<const unsigned char*>(p);
    const size_t room = static_cast<size_t>(end - p);
    length = 1;
    if (s[0] < 0x80) return s[0];
    int need = (s[0] & 0xE0) == 0xC0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : (s[0] & 0xF8) == 0xF0 ? 4 : 1;
    if (need == 1 || static_cast<size_t>(need) > room) return 0xFFFDu;
    for (int i = 1; i < need; ++i)
        if ((s[i] & 0xC0) != 0x80) return 0xFFFDu;
    length = need;
    uint32_t cp = s[0] & (0xFFu >> (need + 1));
    for (int i = 1; i < need; ++i) cp = (cp << 6) | (s[i] & 0x3Fu);
    return cp;
}

inline bool graphemeIn(uint32_t cp, uint32_t lo, uint32_t hi)
{
    return cp >= lo && cp <= hi;
}

inline bool graphemeControl(uint32_t cp)
{
    return cp < 0x20 || graphemeIn(cp, 0x7F, 0x9F) || cp == 0x200B || graphemeIn(cp, 0x200E, 0x200F) ||
           graphemeIn(cp, 0x2028, 0x202E) || graphemeIn(cp, 0x2060, 0x206F) || cp == 0xFEFF;
}

inline bool graphemeExtend(uint32_t cp)
{
    if (cp < 0x300) return false;
    return graphemeIn(cp, 0x300, 0x36F) || graphemeIn(cp, 0x483, 0x489) || graphemeIn(cp, 0x591, 0x5BD) ||
           graphemeIn(cp, 0x610, 0x61A) || graphemeIn(cp, 0x64B, 0x65F) || cp == 0x670 ||
           graphemeIn(cp, 0x6D6, 0x6DC) || graphemeIn(cp, 0x6DF, 0x6E4) || graphemeIn(cp, 0x6EA, 0x6ED) ||
           graphemeIn(cp, 0x900, 0x902) || cp == 0x93A || cp == 0x93C || graphemeIn(cp, 0x941, 0x948) ||
           cp == 0x94D || graphemeIn(cp, 0x951, 0x957) || cp == 0xE31 || graphemeIn(cp, 0xE34, 0xE3A) ||
           graphemeIn(cp, 0xE47, 0xE4E) || graphemeIn(cp, 0x1AB0, 0x1AFF) || graphemeIn(cp, 0x1DC0, 0x1DFF) ||
           cp == 0x200C || graphemeIn(cp, 0x20D0, 0x20FF) || graphemeIn(cp, 0x302A, 0x302F) ||
           graphemeIn(cp, 0x3099, 0x309A) || graphemeIn(cp, 0xFE00, 0xFE0F) || graphemeIn(cp, 0xFE20, 0xFE2F) ||
           graphemeIn(cp, 0x1F3FB, 0x1F3FF) || graphemeIn(cp, 0xE0020, 0xE007F) ||
           graphemeIn(cp, 0xE0100, 0xE01EF);
}

inline bool graphemePictographic(uint32_t cp)
{
    if (cp < 0xA9) return false;
    return cp == 0xA9 || cp == 0xAE || cp == 0x203C || cp == 0x2049 || cp == 0x2122 || cp == 0x2139 ||
           graphemeIn(cp, 0x2194, 0x21AA) || graphemeIn(cp, 0x231A, 0x23FF) || cp == 0x24C2 ||
           graphemeIn(cp, 0x25AA, 0x25FE) || graphemeIn(cp, 0x2600, 0x27BF) ||
           graphemeIn(cp, 0x2934, 0x2935) || graphemeIn(cp, 0x2B05, 0x2B55) || cp == 0x3030 || cp == 0x303D ||
           cp == 0x3297 || cp == 0x3299 || graphemeIn(cp, 0x1F000, 0x1FAFF);
}

inline bool graphemeRegional(uint32_t cp)
{
    return graphemeIn(cp, 0x1F1E6, 0x1F1FF);
}

enum class GraphemeHangul : uint8_t
{
    None,
    L,
    V,
    T,
    LV,
    LVT
};

inline GraphemeHangul graphemeHangul(uint32_t cp)
{
    if (graphemeIn(cp, 0x1100, 0x115F) || graphemeIn(cp, 0xA960, 0xA97C)) return GraphemeHangul::L;
    if (graphemeIn(cp, 0x1160, 0x11A7) || graphemeIn(cp, 0xD7B0, 0xD7C6)) return GraphemeHangul::V;
    if (graphemeIn(cp, 0x11A8, 0x11FF) || graphemeIn(cp, 0xD7CB, 0xD7FB)) return GraphemeHangul::T;
    if (graphemeIn(cp, 0xAC00, 0xD7A3)) return (cp - 0xAC00) % 28 == 0 ? GraphemeHangul::LV : GraphemeHangul::LVT;
    return GraphemeHangul::None;
}

// The byte offset where the grapheme cluster that starts at `byte` ends (UAX #29, without the
// spacing marks and prepended characters of the Indic and Arabic scripts).
inline size_t graphemeNext(const char* text, size_t size, size_t byte)
{
    if (byte >= size) return size;
    const char* end = text + size;
    int length = 1;
    uint32_t prev = graphemeDecode(text + byte, end, length);
    size_t pos = byte + static_cast<size_t>(length);
    int regional = graphemeRegional(prev) ? 1 : 0;
    bool pictographicRun = graphemePictographic(prev);
    bool zwjAfterPictographic = false;
    while (pos < size)
    {
        const uint32_t cp = graphemeDecode(text + pos, end, length);
        bool join;
        if (prev == 0x0D) join = cp == 0x0A;
        else if (graphemeControl(prev) || graphemeControl(cp)) join = false;
        else if (graphemeExtend(cp) || cp == 0x200D) join = true;
        else if (prev == 0x200D && zwjAfterPictographic && graphemePictographic(cp)) join = true;
        else if (graphemeRegional(cp) && graphemeRegional(prev) && (regional & 1)) join = true;
        else
        {
            const GraphemeHangul a = graphemeHangul(prev);
            const GraphemeHangul b = graphemeHangul(cp);
            join = (a == GraphemeHangul::L && (b == GraphemeHangul::L || b == GraphemeHangul::V ||
                                                      b == GraphemeHangul::LV || b == GraphemeHangul::LVT)) ||
                   ((a == GraphemeHangul::LV || a == GraphemeHangul::V) &&
                           (b == GraphemeHangul::V || b == GraphemeHangul::T)) ||
                   ((a == GraphemeHangul::LVT || a == GraphemeHangul::T) && b == GraphemeHangul::T);
        }
        if (!join) break;
        if (cp == 0x200D)
        {
            zwjAfterPictographic = pictographicRun;
            pictographicRun = false;
        }
        else if (graphemePictographic(cp)) pictographicRun = true;
        else if (!graphemeExtend(cp)) pictographicRun = false;
        regional = graphemeRegional(cp) ? regional + 1 : 0;
        prev = cp;
        pos += static_cast<size_t>(length);
    }
    return pos;
}

inline size_t graphemePrevious(const char* text, size_t size, size_t byte)
{
    if (byte > size) byte = size;
    // Between two ASCII letters there is always a boundary: the steps start at the nearest one, not at the start of the text.
    auto letter = [text](size_t i) { return text[i] >= 0x20 && text[i] < 0x7F; };
    size_t at = byte > 0 ? byte - 1 : 0;
    while (at > 0 && !(letter(at) && letter(at - 1))) --at;
    size_t start = at;
    while (at < byte)
    {
        start = at;
        at = graphemeNext(text, size, at);
    }
    return start;
}

inline size_t graphemeNext(const ct::String& text, size_t byte)
{
    return graphemeNext(text.c_str(), text.size(), byte);
}

inline size_t graphemePrevious(const ct::String& text, size_t byte)
{
    return graphemePrevious(text.c_str(), text.size(), byte);
}

} // namespace detail
} // namespace ig
