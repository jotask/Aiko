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
        double elapsed                = 0.0;
        double initialElapsed         = 0.0; // definition, not live timer
        std::uint64_t requestSequence = 0;
        TrafficEndpointId destination = 0; // 0 = any reachable receiver
        std::uint64_t spawned         = 0;
        VehicleType vehicleType       = VehicleType::Car;
        DriverStyle driverStyle       = DriverStyle::Normal;
        bool freightOnly              = false;
    };
}
