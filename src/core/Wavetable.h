#pragma once
#include <memory>
#include <string>
#include <vector>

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

    // frames * 2048 samples. Computed with FFTs: never on the audio thread.
    static std::shared_ptr<const Wavetable> create (std::string name, std::vector<float> samples);
    static std::shared_ptr<const Wavetable> basicShapes();
    static std::shared_ptr<const Wavetable> subShapes(); // sine, rounded, triangle, saw, square, pulse

    const float* row (int frame, int level) const noexcept { return data.data() + size_t (frame) * stride + offset[level]; }
    int frames() const noexcept { return count; }
    const std::string& name() const { return title; }
    const std::vector<float>& source() const { return raw; }
    const float* frame (int f) const { return raw.data() + size_t (f) * kFrameSize; }

private:
    std::string title;
    int count = 0;
    size_t stride = 0;
    size_t offset[levels] {};
    std::vector<float> raw, data;
};
}
