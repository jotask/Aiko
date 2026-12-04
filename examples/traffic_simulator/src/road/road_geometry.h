#pragma once

#include "math/math_vector.h"
#include "road_types.h"

namespace ts
{
    struct RoadGeometry
    {
        aiko::vec2 start = {0.0f};
        aiko::vec2 end = {0.0f};
        aiko::vec2 direction = {0.0f};
        aiko::vec2 normal = {0.0f};
        float length = 0.0f;
        float width = 0.0;
        aiko::vec2 startLeft = {0.0f};
        aiko::vec2 startRight = {0.0f};
        aiko::vec2 endLeft = {0.0f};
        aiko::vec2 endRight = {0.0f};

    };
}