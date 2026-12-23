#pragma once
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

namespace houle
{
// Keeps what was just played, to drag it out as a WAV file: from the first sound after a silence to
// the last one, a minute at most. The memory is only taken once an editor has been opened.
class Takes
{
public:
    static constexpr int seconds = 60;
    // Any thread but the audio thread.
    void start (double rate)
    {
        const auto old = ring.load();
        if (old && std::fabs (old->rate - rate) < 0.5) return;
        auto next = std::make_unique<Ring> (rate);
        ring.store (next.get());
        kept.push_back (std::move (next)); // the audio thread may still be writing in the one before
        if (kept.size() > 3) kept.erase (kept.begin());
    }
    bool started() const noexcept { return ring.load() != nullptr; }
    // Audio thread.
    void add (const float* l, const float* r, int n) noexcept
    {
        auto* x = ring.load (std::memory_order_acquire);
        if (! x) return;
        auto now = x->written.load (std::memory_order_relaxed), last = x->last.load (std::memory_order_relaxed);
        bool waits = x->first.load (std::memory_order_relaxed) == none || now - last > uint64_t (x->rate); // one second of silence is kept, then nothing is written over what was played
        for (int i = 0; i < n; ++i)
        {
            const bool heard = std::fabs (l[i]) + std::fabs (r[i]) > 1e-5f;
            if (waits && ! heard) continue;
            const auto k = size_t (now % x->length) * 2;
            x->data[k].store (l[i], std::memory_order_relaxed); x->data[k + 1].store (r[i], std::memory_order_relaxed);
            if (heard)
            {
                if (waits) x->first.store (now, std::memory_order_relaxed); // another take
                x->last.store (last = now, std::memory_order_relaxed);
            }
            ++now;
            waits = now - last > uint64_t (x->rate);
        }
        x->written.store (now, std::memory_order_release);
    }
    // Any thread but the audio thread.
    double length() const noexcept
    {
        const auto* x = ring.load();
        if (! x || x->first.load() == none) return 0;
        return std::min (double (x->last.load() + 1 - x->first.load()) / x->rate, double (seconds) - 1);
    }
    double get (std::vector<float>& l, std::vector<float>& r) const // the sample rate, 0: nothing was played
    {
        const auto* x = ring.load();
        l.clear(); r.clear();
        if (! x || x->first.load() == none) return 0;
        const auto end = x->last.load() + 1, room = uint64_t (x->length) - uint64_t (x->rate); // what is about to be written over is left out
        const auto from = std::max (x->first.load(), end > room ? end - room : 0);
        for (auto i = from; i < end; ++i) { const auto k = size_t (i % x->length) * 2; l.push_back (x->data[k].load (std::memory_order_relaxed)); r.push_back (x->data[k + 1].load (std::memory_order_relaxed)); }
        return x->rate;
    }
private:
    static constexpr uint64_t none = ~0ull;
    struct Ring
    {
        explicit Ring (double r) : rate (r), length (size_t (r) * seconds), data (length * 2) {}
        double rate; size_t length;
        std::vector<std::atomic<float>> data;
        std::atomic<uint64_t> written { 0 }, first { none }, last { 0 };
    };
    std::atomic<Ring*> ring { nullptr };
    std::vector<std::unique_ptr<Ring>> kept;
};
}
