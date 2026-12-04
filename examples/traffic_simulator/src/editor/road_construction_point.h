#pragma once
#include "math/math_vector.h"
#include "road/road_types.h"

namespace ts
{
    struct RoadConstructionPoint
    {
        aiko::vec2 position = {0.0f};
        NodeId nodeId       = InvalidNodeId;
    };
}