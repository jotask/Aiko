#pragma once

#include <math/math_vector.h>

namespace ts
{
    struct LaneSample
    {
        aiko::vec2 position = {0.0f};
        aiko::vec2 tangent  = {0.0f};

        float distance = 0.0f;
    };
}
