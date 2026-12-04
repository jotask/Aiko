#pragma once

#include "lane/lane_connection.h"

#include <vector>

namespace ts
{
    struct LaneConnectionDefinition
    {
        LaneConnectionId id;
    };

    struct JunctionConnections
    {
        NodeId nodeId = InvalidNodeId;

        std::vector<LaneConnectionDefinition> connections;
    };
}
