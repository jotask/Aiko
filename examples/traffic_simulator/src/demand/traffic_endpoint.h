#pragma once

#include "lane/lane_network.h"

#include <cstdint>

namespace ts
{
    using TrafficEndpointId = std::uint64_t;

    // Fraction of the directed lane length, not a pointer into rebuilt geometry.
    struct TrafficEndpoint
    {
        TrafficEndpointId id = 0;
        LaneId lane;
        float fraction = 0.0f;
        bool enabled   = true;
    };
}
