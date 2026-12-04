#pragma once

#include "lane_sample.h"
#include "lane_types.h"

#include <vector>

namespace ts
{
    enum class LaneTurnType : uint8_t
    {
        Straight,
        Left,
        Right,
        UTurn
    };

    struct LaneConnectionId
    {
        LaneId from;
        LaneId to;

        bool operator==(const LaneConnectionId&) const = default;
    };

    struct LaneConnection
    {
        LaneConnectionId id;

        NodeId nodeId = InvalidNodeId;

        LaneTurnType turnType = LaneTurnType::Straight;

        float turnAngle = 0.0f;
        float length    = 0.0f;

        std::vector<LaneSample> samples;
    };
}
