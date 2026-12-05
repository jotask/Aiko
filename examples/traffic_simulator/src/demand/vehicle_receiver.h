#pragma once
#include "city/city_traffic_models.h"
#include "traffic_endpoint.h"

namespace ts
{
    struct VehicleReceiver
    {
        TrafficEndpoint endpoint;
        std::uint64_t received = 0;
        CityFacility facility{};
    };
}
