#pragma once
#include "traffic_endpoint.h"
#include "vehicle/vehicle_properties.h"

namespace ts
{
    struct VehicleSpawner
    {
        TrafficEndpoint endpoint;
        float interval                = 3.0f;
        float speedKmh                = 30.0f;
        float elapsed                 = 0.0f;
        TrafficEndpointId destination = 0; // 0 = any reachable receiver
        std::uint64_t spawned         = 0;
        VehicleType vehicleType       = VehicleType::Car;
        DriverStyle driverStyle       = DriverStyle::Normal;
        bool freightOnly              = false;
    };
}
