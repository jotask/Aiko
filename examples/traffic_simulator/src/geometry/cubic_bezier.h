#pragma once

#include <math/math_vector.h>

namespace ts
{
    struct CubicBezier
    {
        aiko::vec2 p0 = {0.0f};
        aiko::vec2 p1 = {0.0f};
        aiko::vec2 p2 = {0.0f};
        aiko::vec2 p3 = {0.0f};

        [[nodiscard]] aiko::vec2 evaluate(float t) const;
        [[nodiscard]] aiko::vec2 derivative(float t) const;
        [[nodiscard]] aiko::vec2 secondDerivative(float t) const;
    };
}