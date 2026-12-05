#pragma once
#include "intelligent_driver_model.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ts
{
    struct VehicleMotion
    {
        float speed = 0, distance = 0;
        bool hardLimited = false;
    };
    // Policy-independent integration. Hard constraints remain authoritative.
    inline VehicleMotion integrateVehicle(float dt, float speed, float target, float gap, float leaderSpeed, const DriverParameters& driver, float travelLimit, float lateralRemaining = std::numeric_limits<float>::infinity())
    {
        const float a = IntelligentDriverModel::acceleration(speed, target, gap, leaderSpeed, driver);
        float next    = std::max(0.0f, speed + a * dt);
        if (speed <= target)
            next = std::min(next, target);
        float travel       = (speed + next) * 0.5f * dt;
        const bool limited = travel > travelLimit;
        if (limited)
        {
            travel = travelLimit;
            next   = std::min(next, travel / dt);
        }
        travel = std::min(travel, lateralRemaining);
        return {next, travel, limited};
    }
}
