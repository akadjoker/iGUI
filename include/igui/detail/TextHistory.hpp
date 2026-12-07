#pragma once

#include <ct/string.hpp>
#include <ct/vector.hpp>
#include <stdint.h>

namespace ig
{
namespace detail
{

class TextHistory
{
public:
    struct State
    {
        ct::String text;
        int64_t cursor = 0;
        int64_t anchor = 0;
    };

    enum class Kind
    {
        Other,
        Type,
        Backspace,
        Delete
    };

    static constexpr size_t limit = 256;
    static constexpr size_t byteLimit = 16u * 1024u * 1024u;

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    void clear()
    {
        undo_.clear();
        redo_.clear();
        bytes_ = 0;
        last_ = Kind::Other;
    }

    // Typing in a row, or deleting in a row, from the place the last edit left the cursor, is one step.
    bool merges(Kind kind, int64_t cursor, bool selection) const
    {
        return kind != Kind::Other && kind == last_ && cursor == lastCursor_ && !selection;
    }

    void push(const State& before)
    {
        redo_.clear();
        bytes_ += before.text.size();
        undo_.push_back(before);
        while (undo_.size() > 1 && (undo_.size() > limit || bytes_ > byteLimit))
        {
            bytes_ -= undo_[0].text.size();
            undo_.erase(undo_.begin());
        }
    }

    void committed(Kind kind, int64_t cursorAfter)
    {
        last_ = kind;
        lastCursor_ = cursorAfter;
    }

    void breakMerge() { last_ = Kind::Other; }

    bool undo(State& state)
    {
        if (undo_.empty()) return false;
        redo_.push_back(state);
        state = undo_.back();
        bytes_ -= state.text.size();
        undo_.pop_back();
        last_ = Kind::Other;
        return true;
    }

    bool redo(State& state)
    {
        if (redo_.empty()) return false;
        undo_.push_back(state);
        bytes_ += state.text.size();
        state = redo_.back();
        redo_.pop_back();
        last_ = Kind::Other;
        return true;
    }

private:
    ct::Vector<State> undo_;
    ct::Vector<State> redo_;
    size_t bytes_ = 0;
    Kind last_ = Kind::Other;
    int64_t lastCursor_ = 0;
};

} // namespace detail
} // namespace ig
