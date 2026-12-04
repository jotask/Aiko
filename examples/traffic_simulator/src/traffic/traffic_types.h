#pragma once

#include "lane/lane_connection.h"

namespace ts
{
    enum class ConnectionRule : uint8_t
    {
        Automatic,
        Enabled,
        Disabled
    };

    struct LaneConnectionOverride
    {
        NodeId nodeId = InvalidNodeId;

        LaneConnectionId connectionId;

        ConnectionRule rule = ConnectionRule::Automatic;
    };
}
