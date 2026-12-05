#pragma once
#include "junction_traffic_rules.h"

#include <algorithm>
#include <cmath>

namespace ts
{
    class TrafficFlowPolicy
    {
    public:
        static constexpr float PriorityHorizonSeconds = 8.0f;
        // Reaction margin in the stopping envelope; the hard travel limit
        // remains independent of this advisory speed.
        static float approachCap(float distance, float braking)
        {
            if (!std::isfinite(distance) || !std::isfinite(braking) || braking <= 0.0f || distance <= 0.0f)
                return 0.0f;
            const double b = braking, reaction = 0.5;
            return static_cast<float>(std::sqrt(b * b * reaction * reaction + 2.0 * b * distance) - b * reaction);
        }
        static bool forecastRelevant(float speed, float distance)
        {
            return std::isfinite(speed) && std::isfinite(distance) && distance >= 0.0f && (speed > 0.5f || distance <= 10.0f);
        }
        static bool yieldsToArrival(float clearAt, float priorityEta, bool gaps)
        {
            return !gaps || !JunctionTrafficRules::fitsGap(clearAt, priorityEta, 0.8f);
        }
        static bool equalMerge(float ax, float ay, float bx, float by, float etaA, float etaB)
        {
            const float length = std::hypot(ax, ay) * std::hypot(bx, by);
            return std::isfinite(length) && length > 0.0001f && (ax * bx + ay * by) / length > 0.5f && std::isfinite(etaA) && std::isfinite(etaB) && etaA >= 0.0f && etaB >= 0.0f && etaA <= 2.0f && etaB <= 2.0f;
        }
        // Only speculative requests may rely on a moving downstream leader.
        // Close to commitment actual rear clearance, not a forecast, is required.
        static bool exitAvailable(float actual, float required, float leaderSpeed, float eta, bool revocable)
        {
            if (actual >= required)
                return true;
            if (!revocable || !std::isfinite(actual) || !std::isfinite(required) || !std::isfinite(leaderSpeed) || !std::isfinite(eta) || leaderSpeed <= 0.5f)
                return false;
            return actual + leaderSpeed * std::max(0.0f, eta - 1.0f) >= required;
        }
    };
}
