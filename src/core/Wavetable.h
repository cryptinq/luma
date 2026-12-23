#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>
#include "core/Pages.h"

namespace houle
{
constexpr int kFrameSize = 2048, kMaxFrames = 256;

// Up to 256 single-cycle images, each stored band-limited at 11 levels. The richest levels are
// oversampled: 2048 points read with a short interpolator would leave images near -70 dB.
class Wavetable
{
public:
    static constexpr int levels = 11;
    static constexpr int harmonics (int level) { return level == 0 ? 1023 : 1024 >> level; }
    // The image left by the interpolator is that of the last harmonic, whose amplitude is about
    // 1/h: the fewer the harmonics, the more oversampling it takes to stay below -90 dB.
    static constexpr int bits (int level) { return level == 0 ? 13 : level <= 2 ? 12 : level <= 5 ? 14 - level : 9; }

    // frames * 2048 samples. Computed with FFTs: never on the audio thread. The images it has in common
    // with the previous table are shared with it: redrawing one costs one.
    static std::shared_ptr<const Wavetable> create (std::string name, const std::vector<float>& samples, const Wavetable* previous = nullptr);
    // The same without what is needed to play it: twelve times smaller. For the steps of undo.
    std::shared_ptr<const Wavetable> packed() const;
    static std::shared_ptr<const Wavetable> unpacked (const std::shared_ptr<const Wavetable>&, const Wavetable* previous);
    // Only its name: for one that can be computed again, exactly the same.
    static std::shared_ptr<const Wavetable> named (std::string name);
    bool onlyNamed() const noexcept { return images.empty(); }
    bool sameAs (const Wavetable&) const noexcept; // same name, and images that are shared
    bool playable() const noexcept { return ! rows.empty(); }
    static std::shared_ptr<const Wavetable> basicShapes();
    static std::shared_ptr<const Wavetable> subShapes(); // sine, rounded, triangle, saw, square, pulse

    const float* row (int frame, int level) const noexcept { return rows[size_t (frame)] + offsets[size_t (level)]; }
    int frames() const noexcept { return int (images.size()); }
    const std::string& name() const { return title; }
    std::vector<float> source() const;            // all the images, one after the other
    const float* frame (int f) const { return images[size_t (f)].raw->data(); }

private:
    std::string title;
    using Block = std::shared_ptr<const std::vector<float>>;
    using Levels = std::shared_ptr<const PagedVector<float>>;
    struct Image { Block raw; Levels data; };
    static constexpr size_t offset (int level) { size_t at = 1; for (int l = 0; l < level; ++l) at += (size_t (1) << bits (l)) + 4; return at; }
    void ready();
    std::vector<Image> images;
    std::vector<const float*> rows;
    static const std::array<size_t, levels> offsets;
};
}
