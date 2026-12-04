#pragma once

#include "lane/lane_connection.h"

#include <vector>

namespace ts
{
    struct LaneRoute
    {
        std::vector<LaneId> lanes;
        std::vector<LaneConnectionId> connections;
        double length = 0.0;
    };
}
