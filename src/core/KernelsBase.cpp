#include "core/Kernels.h"
#if defined(__SSE2__) || defined(_M_X64)
 #include <emmintrin.h>
 #define LUMA_X86 1
 #if defined(_MSC_VER)
  #include <intrin.h>
 #endif
#elif defined(__aarch64__) || defined(_M_ARM64)
 #include <arm_neon.h>
#else
 #error "SSE2 or NEON is required"
#endif

namespace luma
{
namespace base
{
constexpr int W = 4;
#if LUMA_X86
using V = __m128; using I = __m128i;
static inline V set1 (float x) { return _mm_set1_ps (x); }
static inline I seti (uint32_t x) { return _mm_set1_epi32 (int (x)); }
static inline V load (const float* p) { return _mm_loadu_ps (p); }
static inline I loadi (const uint32_t* p) { return _mm_loadu_si128 (reinterpret_cast<const __m128i*> (p)); }
static inline void store (float* p, V v) { _mm_storeu_ps (p, v); }
static inline V add (V a, V b) { return _mm_add_ps (a, b); }
static inline V sub (V a, V b) { return _mm_sub_ps (a, b); }
static inline V mul (V a, V b) { return _mm_mul_ps (a, b); }
static inline I andi (I a, I b) { return _mm_and_si128 (a, b); }
static inline I shri (I a, int n) { return _mm_srl_epi32 (a, _mm_cvtsi32_si128 (n)); }
static inline V tofloat (I a) { return _mm_cvtepi32_ps (a); }
static inline V ramp (float s, float d) { return _mm_setr_ps (s, s + d, s + 2 * d, s + 3 * d); }
static inline void gather4 (const float* p, I idx, V& a, V& b, V& c, V& d)
{
    alignas (16) uint32_t k[4];
    _mm_store_si128 (reinterpret_cast<__m128i*> (k), idx);
    a = _mm_loadu_ps (p + k[0]); b = _mm_loadu_ps (p + k[1]); c = _mm_loadu_ps (p + k[2]); d = _mm_loadu_ps (p + k[3]);
    _MM_TRANSPOSE4_PS (a, b, c, d);
}
#else
using V = float32x4_t; using I = uint32x4_t;
static inline V set1 (float x) { return vdupq_n_f32 (x); }
static inline I seti (uint32_t x) { return vdupq_n_u32 (x); }
static inline V load (const float* p) { return vld1q_f32 (p); }
static inline I loadi (const uint32_t* p) { return vld1q_u32 (p); }
static inline void store (float* p, V v) { vst1q_f32 (p, v); }
static inline V add (V a, V b) { return vaddq_f32 (a, b); }
static inline V sub (V a, V b) { return vsubq_f32 (a, b); }
static inline V mul (V a, V b) { return vmulq_f32 (a, b); }
static inline I andi (I a, I b) { return vandq_u32 (a, b); }
static inline I shri (I a, int n) { return vshlq_u32 (a, vdupq_n_s32 (-n)); }
static inline V tofloat (I a) { return vcvtq_f32_u32 (a); }
static inline V ramp (float s, float d) { const float k[4] = { s, s + d, s + 2 * d, s + 3 * d }; return vld1q_f32 (k); }
static inline void gather4 (const float* p, I idx, V& a, V& b, V& c, V& d)
{
    uint32_t k[4];
    vst1q_u32 (k, idx);
    const V e = vld1q_f32 (p + k[0]), f = vld1q_f32 (p + k[1]), g = vld1q_f32 (p + k[2]), h = vld1q_f32 (p + k[3]);
    const float32x4x2_t ef = vtrnq_f32 (e, f), gh = vtrnq_f32 (g, h);
    a = vcombine_f32 (vget_low_f32 (ef.val[0]), vget_low_f32 (gh.val[0]));
    b = vcombine_f32 (vget_low_f32 (ef.val[1]), vget_low_f32 (gh.val[1]));
    c = vcombine_f32 (vget_high_f32 (ef.val[0]), vget_high_f32 (gh.val[0]));
    d = vcombine_f32 (vget_high_f32 (ef.val[1]), vget_high_f32 (gh.val[1]));
}
#endif
// x and y, each through the curve between the rows u and u + 8.
static inline void eight (const float* u, const float* x, const float* y, float t, float* l, float* r)
{
#if LUMA_X86
    const V k = _mm_set1_ps (t), u0 = _mm_load_ps (u), u1 = _mm_load_ps (u + 4);
    const V w0 = add (u0, mul (sub (_mm_load_ps (u + 8), u0), k)), w1 = add (u1, mul (sub (_mm_load_ps (u + 12), u1), k));
    const V s0 = add (mul (load (x), w0), mul (load (x + 4), w1)), s1 = add (mul (load (y), w0), mul (load (y + 4), w1));
    const V h = add (_mm_unpacklo_ps (s0, s1), _mm_unpackhi_ps (s0, s1)), both = add (h, _mm_movehl_ps (h, h)); // left, right
    *l = _mm_cvtss_f32 (both); *r = _mm_cvtss_f32 (_mm_shuffle_ps (both, both, 1));
#else
    const V k = set1 (t), u0 = load (u), u1 = load (u + 4), w0 = add (u0, mul (sub (load (u + 8), u0), k)), w1 = add (u1, mul (sub (load (u + 12), u1), k));
    const V s0 = add (mul (load (x), w0), mul (load (x + 4), w1)), s1 = add (mul (load (y), w0), mul (load (y + 4), w1));
    const V h = vpaddq_f32 (s0, s1), both = vpaddq_f32 (h, h);
    *l = vgetq_lane_f32 (both, 0); *r = vgetq_lane_f32 (both, 1);
#endif
}
static inline void twice (const float* u, const float* v, const float* x, const float* y, const float* x2, const float* y2, float t, float t2, float* l, float* r)
{
    eight (u, x, y, t, l, r); eight (v, x2, y2, t2, l + 1, r + 1);
}
#include "core/KernelsImpl.inl"
}

const Kernels& baseKernels() noexcept
{
    static const Kernels k { base::readRow, base::readRows, base::pan, base::readPair,
#if LUMA_X86
        "SSE2" };
#else
        "NEON" };
#endif
    return k;
}

#if LUMA_X86
const Kernels& avx2Kernels() noexcept;
static bool hasAvx2() noexcept
{
 #if defined(_MSC_VER)
    int r[4];
    __cpuid (r, 0);
    if (r[0] < 7) return false;
    __cpuid (r, 1);
    if ((r[2] & (1 << 27)) == 0 || (r[2] & (1 << 12)) == 0 || (_xgetbv (0) & 6) != 6) return false;
    __cpuidex (r, 7, 0);
    return (r[1] & (1 << 5)) != 0;
 #else
    return __builtin_cpu_supports ("avx2") && __builtin_cpu_supports ("fma");
 #endif
}
const Kernels& kernels() noexcept { static const Kernels& k = hasAvx2() ? avx2Kernels() : baseKernels(); return k; }
#else
const Kernels& kernels() noexcept { return baseKernels(); }
#endif
}
