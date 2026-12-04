#pragma once

#include "road_sample.h"

#include <vector>

namespace ts
{
    struct RoadGeometry
    {
        std::vector<RoadSample> samples;

        float length = 0.0f;
        float width  = 0.0f;
    };
}