// Included by one file per instruction set, inside its own namespace. V is a vector of floats with
// W lanes, given by the including file.
static inline float hermite (const float* p, float t) noexcept
{
    const float c = 0.5f * (p[1] - p[-1]), v = p[0] - p[1], w = c + v, a = w + v + 0.5f * (p[2] - p[0]), b = w + a;
    return (((a * t) - b) * t + c) * t + p[0];
}

static void readRow (const float* row, int bits, const uint32_t* phase, float w, float dw, float* out, int n)
{
    const int shift = 32 - bits;
    const uint32_t mask = (1u << shift) - 1;
    const float scale = 1.0f / float (1u << shift);
    int i = 0;
    V weight = ramp (w, dw);
    const V step = set1 (dw * W), half = set1 (0.5f), sc = set1 (scale);
    for (; i + W <= n; i += W)
    {
        const I ph = loadi (phase + i);
        const V t = mul (tofloat (andi (ph, seti (mask))), sc);
        V a, b, c, d;
        gather4 (row - 1, shri (ph, shift), a, b, c, d);
        const V m = mul (half, sub (c, a)), v = sub (b, c), s = add (m, v), q = add (add (s, v), mul (half, sub (d, b))), r = add (s, q);
        const V y = add (mul (add (mul (sub (mul (q, t), r), t), m), t), b);
        store (out + i, add (load (out + i), mul (y, weight)));
        weight = add (weight, step);
    }
    for (; i < n; ++i) out[i] += (w + float (i) * dw) * hermite (row + (phase[i] >> shift), float (phase[i] & mask) * scale);
}

static void readRows (const float* const* rows, const int* bits, const uint8_t* level, const uint32_t* phase, const float* weight, float* out, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const int shift = 32 - bits[level[i]];
        out[i] += weight[i] * hermite (rows[level[i]] + (phase[i] >> shift), float (phase[i] & ((1u << shift) - 1)) / float (1u << shift));
    }
}

static void pan (const float* x, float gl, float dgl, float gr, float dgr, float* l, float* r, int n)
{
    int i = 0;
    V a = ramp (gl, dgl), b = ramp (gr, dgr);
    const V da = set1 (dgl * W), db = set1 (dgr * W);
    for (; i + W <= n; i += W)
    {
        const V s = load (x + i);
        store (l + i, add (load (l + i), mul (s, a)));
        store (r + i, add (load (r + i), mul (s, b)));
        a = add (a, da); b = add (b, db);
    }
    for (; i < n; ++i) { l[i] += x[i] * (gl + float (i) * dgl); r[i] += x[i] * (gr + float (i) * dgr); }
}

static void readPair (const float* curves, int places, const float* a, const float* b, double top, double down, double at, double step, double dstep, const float* ahead, float scale, float* l, float* r, int n)
{
    int j = 0;
    // The usual case: nothing bends the way, all of it within the recording. Two samples at a time.
    if (! ahead)
    {
        // It never turns round on the way: what is read is between where it begins and where it ends.
        const double last = at + (step + dstep * (0.5 * (n - 2))) * (n - 1), room = top / down - 1;
        if (step * (step + dstep * n) >= 0 && at >= 0 && last >= 0 && at <= room && last <= room)
            for (; j + 2 <= n; j += 2)
            {
                const double p0 = at * down, p1 = (at + step) * down;
                at += step + step + dstep; step += dstep + dstep;
                const int i0 = int (p0), i1 = int (p1);
                const float f0 = float (p0 - i0) * float (places), f1 = float (p1 - i1) * float (places);
                const int q0 = int (f0), q1 = int (f1);
                twice (curves + q0 * 8, curves + q1 * 8, a + i0 - 3, b + i0 - 3, a + i1 - 3, b + i1 - 3, f0 - float (q0), f1 - float (q1), l + j, r + j);
            }
    }
    for (; j < n; ++j)
    {
        const double p = (at + (ahead ? double (ahead[j] * scale) : 0.0)) * down;
        at += step; step += dstep;
        if (! (p >= 0 && p <= top)) { l[j] = r[j] = 0; continue; }
        const int i = int (p);
        const float f = float (p - i) * float (places);
        const int q = int (f);
        eight (curves + q * 8, a + i - 3, b + i - 3, f - float (q), l + j, r + j);
    }
}
