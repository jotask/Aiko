#include "cubic_bezier.h"

namespace ts
{
    aiko::vec2 CubicBezier::evaluate(float t) const
    {
        const float u = 1.0f - t;

        const float uu = u * u;
        const float tt = t * t;

        return p0 * (uu * u)
             + p1 * (3.0f * uu * t)
             + p2 * (3.0f * u * tt)
             + p3 * (tt * t);
    }

    aiko::vec2 CubicBezier::derivative(float t) const
    {
        const float u = 1.0f - t;

        return (p1 - p0) * (3.0f * u * u)
             + (p2 - p1) * (6.0f * u * t)
             + (p3 - p2) * (3.0f * t * t);
    }

    aiko::vec2 CubicBezier::secondDerivative(float t) const
    {
        const float u = 1.0f - t;

        return (p2 - p1 * 2.0f + p0) * (6.0f * u)
             + (p3 - p2 * 2.0f + p1) * (6.0f * t);
    }
}