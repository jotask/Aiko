#pragma once

#include "road_types.h"

#include <math/math_vector.h>

namespace ts
{
    struct RoadNode
    {
        NodeId id;
        aiko::vec2 position;
    };
}