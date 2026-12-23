#pragma once
#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>

namespace houle
{
// Hands a prepared object (wavetable, sample, modulation plan…) to the audio thread without a lock.
// The audio thread announces what it uses (a hazard pointer) and never frees anything: objects are
// released by whoever publishes or collects, never by the audio thread.
template <class T> class Slot
{
public:
    // Any thread but the audio thread; calls must not overlap each other.
    void publish (std::shared_ptr<const T> next)
    {
        const T* p = next.get();
        if (next) owned.push_back (std::move (next));
        pending.store (p, std::memory_order_seq_cst);
        collect();
    }
    void collect()
    {
        const T* a = pending.load (std::memory_order_seq_cst);
        const T* b = inUse.load (std::memory_order_seq_cst);
        owned.erase (std::remove_if (owned.begin(), owned.end(), [&] (auto& o) { return o.get() != a && o.get() != b; }), owned.end());
    }
    std::shared_ptr<const T> latest() const
    {
        const T* a = pending.load();
        for (auto& o : owned) if (o.get() == a) return o;
        return {};
    }
    // What the audio thread has announced. Null when that is no longer owned: it was too late, and it will not use it.
    std::shared_ptr<const T> used() const
    {
        const T* b = inUse.load (std::memory_order_seq_cst);
        for (auto& o : owned) if (o.get() == b) return o;
        return {};
    }
    size_t alive() const { return owned.size(); }

    // Audio thread.
    bool changed() const noexcept { return pending.load (std::memory_order_acquire) != inUse.load (std::memory_order_relaxed); }
    const T* adopt() noexcept
    {
        const T* p = pending.load (std::memory_order_seq_cst);
        for (int tries = 0; tries < 8; ++tries)
        {
            inUse.store (p, std::memory_order_seq_cst);
            const T* again = pending.load (std::memory_order_seq_cst);
            if (again == p) return p;
            p = again;
        }
        inUse.store (nullptr, std::memory_order_seq_cst); // published in a tight loop: next block will do
        return nullptr;
    }
    const T* get() const noexcept { return inUse.load (std::memory_order_relaxed); }

private:
    template <class> friend struct SlotProbe; // tests
    std::atomic<const T*> pending { nullptr }, inUse { nullptr };
    std::vector<std::shared_ptr<const T>> owned;
};
}
