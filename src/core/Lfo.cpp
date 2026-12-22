#include "core/Lfo.h"
#include "core/Envelope.h"

namespace houle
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
}
