#pragma once

#include <math/math_vector.h>

namespace ts
{
    struct RoadSample
    {
        aiko::vec2 position = {0.0f};
        aiko::vec2 tangent  = {0.0f};
        aiko::vec2 normal   = {0.0f};

        aiko::vec2 left  = {0.0f};
        aiko::vec2 right = {0.0f};

        float t        = 0.0f;
        float distance = 0.0f;
    };
}