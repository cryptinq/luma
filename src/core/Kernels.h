#pragma once
#include <cstdint>

namespace houle
{
// Inner loops with explicit SIMD. The best version for the processor is chosen at run time.
struct Kernels
{
    // out[i] += (w + i * dw) * row(phase[i]), 4-point Hermite. The row holds 2^bits samples and
    // can be read from index -1 to size + 1.
    void (*readRow) (const float* row, int bits, const uint32_t* phase, float w, float dw, float* out, int n);
    // Same, with a row for each sample: rows[level[i]], and weight[i].
    void (*readRows) (const float* const* rows, const int* bits, const uint8_t* level, const uint32_t* phase, const float* weight, float* out, int n);
    // l[i] += x[i] * (gl + i * dgl), r[i] += x[i] * (gr + i * dgr)
    void (*pan) (const float* x, float gl, float dgl, float gr, float dgr, float* l, float* r, int n);
    const char* name;
};
const Kernels& kernels() noexcept;
const Kernels& baseKernels() noexcept;
}
