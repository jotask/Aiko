#pragma once
#include "vehicle_types.h"
#include "navigation/traffic_route.h"

namespace ts
{
    struct Vehicle
    {
        VehicleId id = 0;
        TrafficEndpointId source = 0;
        TrafficEndpointId receiver = 0;
        TrafficRoute trip;
        std::size_t laneIndex = 0;
        VehiclePathPart part = VehiclePathPart::Lane;
        float distance = 0.0f;
        float speed = 0.0f; // metres per second
    };
}
