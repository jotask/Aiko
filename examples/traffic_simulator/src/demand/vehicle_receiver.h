#pragma once
#include "traffic_endpoint.h"

namespace ts
{
    struct VehicleReceiver
    {
        TrafficEndpoint endpoint;
        std::uint64_t received = 0;
    };
}
