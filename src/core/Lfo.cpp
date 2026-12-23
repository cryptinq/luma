#include "core/Lfo.h"
#include "core/Envelope.h"

namespace luma
{
float Shape::at (float x) const
{
    if (points.empty()) return 0;
    if (x <= points.front().x) return points.front().y;
    for (size_t i = points.size() - 1; i-- > 0;)
        if (x >= points[i].x)
        {
            const auto &a = points[i], &b = points[i + 1];
            const float w = b.x - a.x;
            if (w <= 1e-6f || x >= b.x) return b.y;
            // The curve pulls towards the upper-left when the segment rises, and mirrors when it falls.
            return a.y + (b.y - a.y) * Envelope::shape ((x - a.x) / w, a.curve);
        }
    return points.back().y;
}

ShapeTable::ShapeTable (const Shape& s)
{
    for (int i = 0; i <= size; ++i) y[size_t (i)] = clamp (s.at (float (i) / size), 0.0f, 1.0f);
    // The last entry is the end of the curve, not its next beginning.
    y[size_t (size)] = s.points.empty() ? 0 : clamp (s.points.back().y, 0.0f, 1.0f);
    y[size_t (size + 1)] = y[size_t (size)];
    if (s.loop >= 0 && s.loop < int (s.points.size())) loopStart = s.points[size_t (s.loop)].x;
}

std::vector<PathPoint> Path::line (int each) const
{
    std::vector<PathPoint> v;
    const int n = int (points.size());
    if (n < 2) return points;
    const auto at = [&] (int i) { return points[size_t (closed ? (i + n) % n : clamp (i, 0, n - 1))]; };
    for (int i = 0; i < (closed ? n : n - 1); ++i)
    {
        const auto a = at (i - 1), b = at (i), c = at (i + 1), d = at (i + 2);
        for (int k = 0; k < each; ++k)
        {
            const float t = float (k) / float (each);
            const auto go = [&] (float p, float q, float r, float s)
            {
                if (! round) return q + (r - q) * t;
                return clamp (q + 0.5f * t * (r - p + t * (2 * p - 5 * q + 4 * r - s + t * (3 * (q - r) + s - p))), 0.0f, 1.0f);
            };
            v.push_back ({ go (a.x, b.x, c.x, d.x), go (a.y, b.y, c.y, d.y) });
        }
    }
    v.push_back (at (closed ? 0 : n - 1));
    return v;
}

LfoCurves::LfoCurves (const Path& p)
{
    const auto v = p.line();
    std::vector<double> farther (std::max<size_t> (1, v.size()));
    for (size_t i = 1; i < v.size(); ++i) farther[i] = farther[i - 1] + std::hypot (double (v[i].x - v[i - 1].x), double (v[i].y - v[i - 1].y));
    size_t k = 0;
    for (int i = 0; i <= ShapeTable::size; ++i)
    {
        const double d = farther.back() * i / ShapeTable::size;
        while (k + 2 < v.size() && farther[k + 1] < d) ++k;
        PathPoint q = v.empty() ? PathPoint() : v[std::min (k, v.size() - 1)];
        if (k + 1 < v.size() && farther[k + 1] > farther[k]) { const float t = float (clamp ((d - farther[k]) / (farther[k + 1] - farther[k]), 0.0, 1.0)); q.x += (v[k + 1].x - q.x) * t; q.y += (v[k + 1].y - q.y) * t; }
        x.y[size_t (i)] = q.x; y.y[size_t (i)] = q.y;
    }
    x.y[size_t (ShapeTable::size + 1)] = x.y[size_t (ShapeTable::size)]; y.y[size_t (ShapeTable::size + 1)] = y.y[size_t (ShapeTable::size)];
}

namespace
{
struct Course
{
    static constexpr int turns = 512, each = 64, count = turns * each;
    std::vector<PathPoint> p;
    explicit Course (bool lorenz)
    {
        struct D { double x, y, z; };
        const auto slope = [&] (D a) { return lorenz ? D { 10 * (a.y - a.x), a.x * (28 - a.z) - a.y, a.x * a.y - 8.0 / 3 * a.z } : D { -a.y - a.z, a.x + 0.2 * a.y, 0.2 + a.z * (a.x - 5.7) }; };
        const double turn = lorenz ? 0.75 : 5.9; // of its own time, about
        constexpr int fine = 16;
        const double h = turn / each / fine;
        D a = lorenz ? D { 1, 2, 20 } : D { 1, -4, 0 };
        std::vector<D> v;
        for (int i = -40 * each; i < count + each; ++i)
        {
            if (i >= 0) v.push_back (a);
            // Two computers would part after some thirty turns, from the last digit on: it is dropped before that.
            if (i % (8 * each) == 0) for (double* q : { &a.x, &a.y, &a.z }) *q = std::floor (*q * 4096 + 0.5) / 4096;
            for (int k = 0; k < fine; ++k)
            {
                const auto go = [&] (D d, double t) { return D { a.x + d.x * t, a.y + d.y * t, a.z + d.z * t }; };
                const D b = slope (a), c = slope (go (b, h / 2)), d = slope (go (c, h / 2)), e = slope (go (d, h));
                a = { a.x + h / 6 * (b.x + 2 * c.x + 2 * d.x + e.x), a.y + h / 6 * (b.y + 2 * c.y + 2 * d.y + e.y), a.z + h / 6 * (b.z + 2 * c.z + 2 * d.z + e.z) };
            }
        }
        // Lorenz from the front, Rossler from above.
        const auto up = [&] (const D& d) { return lorenz ? d.z : d.y; };
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (auto& d : v) { x0 = std::min (x0, d.x); x1 = std::max (x1, d.x); y0 = std::min (y0, up (d)); y1 = std::max (y1, up (d)); }
        for (auto& d : v) p.push_back ({ float ((d.x - x0) / (x1 - x0)), float ((up (d) - y0) / (y1 - y0)) });
        // The end glides into the beginning.
        for (int i = 0; i < each; ++i)
        {
            float t = float (i) / each; t = t * t * (3 - 2 * t);
            auto &from = p[size_t (count + i)], &to = p[size_t (i)];
            to = { from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t };
        }
        p.resize (size_t (count));
    }
};
const Course& course (bool lorenz) { static const Course a (true), b (false); return lorenz ? a : b; }
}
void prepareChaos() { course (true); }
void chaosAt (int kind, double turns, float& x, float& y) noexcept
{
    const auto& c = course (kind == LfoKind::Lorenz);
    const double t = (turns - Course::turns * std::floor (turns / Course::turns)) * Course::each;
    const int i = std::min (int (t), Course::count - 1);
    const float f = float (t - i);
    const auto get = [&] (int k) { return c.p[size_t ((k + Course::count) % Course::count)]; };
    const auto a = get (i - 1), b = get (i), d = get (i + 1), e = get (i + 2);
    const auto go = [f] (float p, float q, float r, float s) { return clamp (q + 0.5f * f * (r - p + f * (2 * p - 5 * q + 4 * r - s + f * (3 * (q - r) + s - p))), 0.0f, 1.0f); };
    x = go (a.x, b.x, d.x, e.x); y = go (a.y, b.y, d.y, e.y);
}
}
