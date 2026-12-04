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

        // Effective connections for the editor; rebuilt from policy and geometry.
        std::vector<LaneConnectionDefinition> connections;
        std::vector<LaneConnectionDefinition> enabledOverrides;
        std::vector<LaneConnectionDefinition> disabledOverrides;
        bool automatic = true;
    };
}
