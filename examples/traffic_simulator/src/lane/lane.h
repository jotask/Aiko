#pragma once

#include "lane_sample.h"
#include "lane_types.h"

#include <vector>

namespace ts
{
    struct Lane
    {
        LaneId id;

        NodeId startNodeId = InvalidNodeId;
        NodeId endNodeId   = InvalidNodeId;

        float width      = 0.0f;
        float length     = 0.0f;
        float speedLimit = 50.0f / 3.6f; // m/s

        std::vector<LaneSample> samples;
    };
}