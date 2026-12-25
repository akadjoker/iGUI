#pragma once
// Finding a text in another whatever the case of its ASCII letters: the filters of the widgets.

#include "Widget.hpp"

namespace ig
{
namespace retained
{

inline unsigned char asciiLower(unsigned char ch)
{
    return ch >= 'A' && ch <= 'Z' ? static_cast<unsigned char>(ch + ('a' - 'A')) : ch;
}

inline bool containsIgnoringCase(const String& text, const String& needle)
{
    const size_t size = text.size(), count = needle.size();
    if (count == 0) return true;
    const char* const s = text.c_str();
    const char* const n = needle.c_str();
    const unsigned char first = asciiLower(static_cast<unsigned char>(n[0]));
    for (size_t start = 0; start + count <= size; ++start)
    {
        if (asciiLower(static_cast<unsigned char>(s[start])) != first) continue;
        size_t i = 1;
        while (i < count && asciiLower(static_cast<unsigned char>(s[start + i])) == asciiLower(static_cast<unsigned char>(n[i]))) ++i;
        if (i == count) return true;
    }
    return false;
}

} // namespace retained
} // namespace ig
