// Compiled with AVX2 and FMA enabled: include nothing here that defines inline functions used elsewhere.
#include "core/Kernels.h"
#if defined(__SSE2__) || defined(_M_X64)
#include <immintrin.h>
namespace luma
{
namespace avx2
{
constexpr int W = 8;
using V = __m256; using I = __m256i;
static inline V set1 (float x) { return _mm256_set1_ps (x); }
static inline I seti (uint32_t x) { return _mm256_set1_epi32 (int (x)); }
static inline V load (const float* p) { return _mm256_loadu_ps (p); }
static inline I loadi (const uint32_t* p) { return _mm256_loadu_si256 (reinterpret_cast<const __m256i*> (p)); }
static inline void store (float* p, V v) { _mm256_storeu_ps (p, v); }
static inline V add (V a, V b) { return _mm256_add_ps (a, b); }
static inline V sub (V a, V b) { return _mm256_sub_ps (a, b); }
static inline V mul (V a, V b) { return _mm256_mul_ps (a, b); }
static inline I andi (I a, I b) { return _mm256_and_si256 (a, b); }
static inline I shri (I a, int n) { return _mm256_srl_epi32 (a, _mm_cvtsi32_si128 (n)); }
static inline V tofloat (I a) { return _mm256_cvtepi32_ps (a); }
static inline V ramp (float s, float d) { return _mm256_setr_ps (s, s + d, s + 2 * d, s + 3 * d, s + 4 * d, s + 5 * d, s + 6 * d, s + 7 * d); }
static inline V pair (const float* lo, const float* hi) { return _mm256_insertf128_ps (_mm256_castps128_ps256 (_mm_loadu_ps (lo)), _mm_loadu_ps (hi), 1); }
static inline void gather4 (const float* p, I idx, V& a, V& b, V& c, V& d)
{
    alignas (32) uint32_t k[8];
    _mm256_store_si256 (reinterpret_cast<__m256i*> (k), idx);
    const V e = pair (p + k[0], p + k[4]), f = pair (p + k[1], p + k[5]), g = pair (p + k[2], p + k[6]), h = pair (p + k[3], p + k[7]);
    const V ef0 = _mm256_unpacklo_ps (e, f), ef1 = _mm256_unpackhi_ps (e, f), gh0 = _mm256_unpacklo_ps (g, h), gh1 = _mm256_unpackhi_ps (g, h);
    a = _mm256_shuffle_ps (ef0, gh0, 0x44); b = _mm256_shuffle_ps (ef0, gh0, 0xEE);
    c = _mm256_shuffle_ps (ef1, gh1, 0x44); d = _mm256_shuffle_ps (ef1, gh1, 0xEE);
}
// x and y, each through the curve between the rows u and u + 8.
static inline void eight (const float* u, const float* x, const float* y, float t, float* l, float* r)
{
    const V u0 = _mm256_load_ps (u), w = _mm256_fmadd_ps (sub (_mm256_load_ps (u + 8), u0), set1 (t), u0), s = mul (load (x), w), z = mul (load (y), w);
    const V h = _mm256_hadd_ps (s, z);                                                     // 2 sums of x, 2 of y, for each half
    const __m128 q = _mm_add_ps (_mm256_castps256_ps128 (h), _mm256_extractf128_ps (h, 1)); // x x y y
    const __m128 both = _mm_hadd_ps (q, q);
    *l = _mm_cvtss_f32 (both); *r = _mm_cvtss_f32 (_mm_shuffle_ps (both, both, 1));
}
// The same for two samples: the sums are made together.
static inline void twice (const float* u, const float* v, const float* x, const float* y, const float* x2, const float* y2, float t, float t2, float* l, float* r)
{
    const V u0 = _mm256_load_ps (u), v0 = _mm256_load_ps (v);
    const V w = _mm256_fmadd_ps (sub (_mm256_load_ps (u + 8), u0), set1 (t), u0), w2 = _mm256_fmadd_ps (sub (_mm256_load_ps (v + 8), v0), set1 (t2), v0);
    const V h = _mm256_hadd_ps (_mm256_hadd_ps (mul (load (x), w), mul (load (y), w)), _mm256_hadd_ps (mul (load (x2), w2), mul (load (y2), w2)));
    const __m128 all = _mm_add_ps (_mm256_castps256_ps128 (h), _mm256_extractf128_ps (h, 1)), both = _mm_shuffle_ps (all, all, 0xD8); // left, right, left, right
    _mm_storel_pi (reinterpret_cast<__m64*> (l), both); _mm_storeh_pi (reinterpret_cast<__m64*> (r), both);
}
#include "core/KernelsImpl.inl"
}
const Kernels& avx2Kernels() noexcept
{
    static const Kernels k { avx2::readRow, avx2::readRows, avx2::pan, avx2::readPair, "AVX2" };
    return k;
}
}
#endif
