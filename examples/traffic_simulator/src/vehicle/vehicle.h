#pragma once
#include "lane_change.h"
#include "navigation/traffic_route.h"
#include "vehicle_properties.h"
#include "vehicle_types.h"

#include <optional>

namespace ts
{
    struct Vehicle
    {
        static constexpr float DefaultLength = 4.0f;
        static constexpr float DefaultWidth  = 1.7f;

        VehicleId id               = 0;
        TrafficEndpointId source   = 0;
        TrafficEndpointId receiver = 0;
        TrafficRoute trip;
        std::size_t laneIndex = 0;
        VehiclePathPart part  = VehiclePathPart::Lane;
        float distance        = 0.0f;
        float speed           = 0.0f; // current speed, m/s
        float desiredSpeed    = 8.33f;
        float acceleration    = 0.0f;
        float length          = DefaultLength;
        float width           = DefaultWidth;
        VehicleType type      = VehicleType::Car;
        DriverStyle style     = DriverStyle::Normal;
        DriverParameters driver{};
        float lateralAcceleration = 2.5f;
        std::optional<LaneChange> laneChange;
        float laneChangeCooldown = 0.0f;
        unsigned policyRoll      = 0; // stable journey percentile, not admission order
    };
}
