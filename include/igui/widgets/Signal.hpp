#pragma once
#include <cstdint>
#include <ct/vector.hpp>
#include <type_traits> // ~6k lines — replaces <functional> (~28k) + <algorithm> (~17k)

// ═════════════════════════════════════════════════════════════════════════════
//  Signal<Args...>  — lightweight signal/slot, Qt-style type erasure.
//
//  No ct::Function: stores callable as heap-allocated closure + raw fn ptr,
//  same technique Qt's moc generates but in pure C++17, header-only.
//
//  Usage:
//      Signal<int> onValueChanged;
//      auto id = onValueChanged.connect([](int v) { printf("%d\n", v); });
//      onValueChanged.emit(42);
//      onValueChanged.disconnect(id);
// ═════════════════════════════════════════════════════════════════════════════

namespace ig
{
namespace retained
{

template<typename... Args>
class Signal
{
public:
    using SlotId = uint32_t;

    /// Connect any callable (lambda, function pointer, functor).
    /// Returns a unique ID for later disconnection.
    template<typename F>
    SlotId connect(F&& fn)
    {
        using FD = typename std::decay<F>::type;
        auto* copy = new FD(static_cast<F&&>(fn));
        Core& core = ensureCore();
        // Captureless lambdas: FD is baked in at instantiation → valid fn ptr.
        core.slots.push_back({ core.nextId++, false, copy,
            [](void* ctx, Args... args) { (*static_cast<FD*>(ctx))(static_cast<Args>(args)...); },
            [](void* ctx) { delete static_cast<FD*>(ctx); } });
        return core.slots.back().id;
    }

    // A handler may disconnect any slot, itself included, while the signal is
    // emitting: the slot is only marked dead then, and freed once the outermost
    // emit is done, so the closure that is running is never freed under it.
    void disconnect(SlotId id)
    {
        if (!core_) return;
        for (auto it = core_->slots.begin(); it != core_->slots.end(); ++it)
        {
            if (it->id == id && !it->dead)
            {
                if (core_->emitting > 0)
                {
                    it->dead = true;
                    core_->pendingCleanup = true;
                    return;
                }
                it->destroy(it->ctx);
                core_->slots.erase(it);
                return;
            }
        }
    }

    void disconnectAll()
    {
        if (!core_) return;
        if (core_->emitting > 0)
        {
            for (auto& s: core_->slots) s.dead = true;
            core_->pendingCleanup = true;
            return;
        }
        for (auto& s: core_->slots) s.destroy(s.ctx);
        core_->slots.clear();
    }

    // Slots connected by a handler wait for the next emit; slots are copied before
    // the call because connecting may move the array; and a handler that destroys
    // the signal ends the emit without it being read again. The closures of a
    // signal destroyed that way are freed by the outermost emit, once the closure
    // that was running has returned.
    void emit(Args... args) const
    {
        if (!core_) return;
        Core& core = *core_;
        EmitFrame frame;
        frame.outer = core.frame;
        core.frame = &frame;
        ++core.emitting;
        const auto count = core.slots.size();
        for (decltype(core.slots.size()) i = 0; i < count; ++i)
        {
            if (core.slots[i].dead) continue;
            const Slot slot = core.slots[i];
            slot.call(slot.ctx, static_cast<Args>(args)...);
            if (frame.destroyed)
            {
                if (frame.outer)
                {
                    frame.outer->destroyed = true;
                    for (auto& orphan: frame.orphans) frame.outer->orphans.push_back(orphan);
                }
                else
                {
                    for (auto& orphan: frame.orphans) orphan.destroy(orphan.ctx);
                }
                return;
            }
        }
        core.frame = frame.outer;
        if (--core.emitting == 0 && core.pendingCleanup) core.removeDead();
    }

    bool empty() const
    {
        if (!core_) return true;
        for (const auto& s: core_->slots)
            if (!s.dead) return false;
        return true;
    }

    ~Signal()
    {
        if (!core_) return;
        if (core_->frame)
        {
            core_->frame->destroyed = true;
            for (auto& s: core_->slots) core_->frame->orphans.push_back(s);
        }
        else
        {
            for (auto& s: core_->slots) s.destroy(s.ctx);
        }
        delete core_;
    }

    // Non-copyable (owns heap allocations)
    Signal() = default;
    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;
    // A signal that is emitting is not moved from (its closures are running). Assigning frees the closures this signal had.
    Signal(Signal&& other) noexcept
    {
        take(other);
    }
    Signal& operator=(Signal&& other) noexcept
    {
        if (this != &other)
        {
            disconnectAll();
            take(other);
        }
        return *this;
    }

private:
    struct Slot
    {
        SlotId id;
        bool dead;
        void* ctx;
        void (*call)(void*, Args...);
        void (*destroy)(void*);
    };

    struct EmitFrame
    {
        bool destroyed = false;
        ct::Vector<Slot> orphans;
        EmitFrame* outer = nullptr;
    };

    // Made by the first connect: a widget has eight signals and most are never connected, so each costs one pointer.
    struct Core
    {
        ct::Vector<Slot> slots;
        EmitFrame* frame = nullptr;
        SlotId nextId = 1;
        int emitting = 0;
        bool pendingCleanup = false;

        void removeDead()
        {
            for (auto it = slots.begin(); it != slots.end();)
            {
                if (it->dead)
                {
                    it->destroy(it->ctx);
                    it = slots.erase(it);
                }
                else
                {
                    ++it;
                }
            }
            pendingCleanup = false;
        }
    };

    Core& ensureCore()
    {
        if (!core_)
        {
            core_ = new Core;
            core_->slots.reserve(1); // (one slot is the usual case; the vector would start at eight)
        }
        return *core_;
    }

    void take(Signal& other)
    {
        if (!other.core_ || other.core_->emitting > 0) return;
        Core& core = ensureCore();
        for (auto& s: other.core_->slots) core.slots.push_back(s);
        other.core_->slots.clear();
        if (other.core_->nextId > core.nextId) core.nextId = other.core_->nextId;
    }

    Core* core_ = nullptr;
};

} // namespace retained
} // namespace ig
