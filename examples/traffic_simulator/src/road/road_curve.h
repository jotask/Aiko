#pragma once
#include "math/math_vector.h"

namespace ts
{
    enum class RoadCurveType
    {
        Straight,
        CubicBezier
    };

    struct RoadCurve
    {
        RoadCurveType type            = RoadCurveType::Straight;
        aiko::vec2 startControlOffset = {0.0f};
        aiko::vec2 endControlOffset   = {0.0f};
    };
}