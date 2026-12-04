#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace ts
{
    struct DriverParameters
    {
        float acceleration = 1.8f;       // m/s^2
        float comfortableBraking = 2.5f; // m/s^2
        float emergencyBraking = 9.0f;   // m/s^2 (normal integration limit)
        float timeHeadway = 1.4f;        // seconds
        float minimumGap = 2.0f;         // bumper-to-bumper metres
    };

    class IntelligentDriverModel
    {
    public:
        // gap is bumper-to-bumper distance; an infinite gap means free road.
        static float acceleration(float speed, float desiredSpeed, float gap,
                                  float leaderSpeed, const DriverParameters& p)
        {
            const float v = std::max(0.0f, speed);
            const float v0 = std::max(0.1f, desiredSpeed);
            const float ratio = v / v0;
            const float freeRoad = 1.0f - ratio * ratio * ratio * ratio;
            float interaction = 0.0f;
            if (std::isfinite(gap))
            {
                const float closingSpeed = v - std::max(0.0f, leaderSpeed);
                const float dynamicGap = v * p.timeHeadway +
                    v * closingSpeed / (2.0f * std::sqrt(p.acceleration * p.comfortableBraking));
                const float desiredGap = p.minimumGap + std::max(0.0f, dynamicGap);
                const float x = desiredGap / std::max(0.05f, gap);
                interaction = x * x;
            }
            return std::clamp(p.acceleration * (freeRoad - interaction),
                              -p.emergencyBraking, p.acceleration);
        }
    };
}
