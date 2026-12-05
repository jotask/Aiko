#pragma once

#include "junction_right_of_way.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace ts
{
    // Advisory scheduling: physical occupancy and conflict checks remain
    // independent. A speculative grant may be relinquished only with room
    // to react and brake comfortably before the protected stop line.
    class JunctionFlowModel
    {
    public:
        static bool canRevoke(float speed, float stopDistance, float braking)
        {
            if (!std::isfinite(speed) || speed < 0.0f || !std::isfinite(stopDistance) || !std::isfinite(braking) || braking <= 0.0f)
                return false;
            const double required = double(speed) * speed / (2.0 * braking) + speed + 0.5;
            return double(stopDistance) > required;
        }

        // For a future, not-yet-requestable junction use a braking envelope
        // instead of pretending there is a stopped car at its mouth.
        static float futureStopSpeed(float distance, float braking)
        {
            if (!std::isfinite(distance) || !std::isfinite(braking) || braking <= 0.0f)
                return 0.0f;
            return static_cast<float>(std::min(double(std::numeric_limits<float>::max()), std::sqrt(2.0 * double(braking) * std::max(0.0, double(distance)))));
        }

        template<class Requests, class Conflicts>
        static bool retainSpeculativeGrant(const Requests& ordered, std::size_t i, Conflicts&& conflicts)
        {
            const auto& r = ordered[i];
            if (!r.mayRevoke)
                return true;
            // Requests are already ordered by RightOfWayModel, including gap
            // acceptance. Do not undo a gap that legitimately put yield first.
            for (std::size_t j = 0; j < i; ++j)
            {
                const auto& other = ordered[j];
                if (other.node == r.node && other.priority.priority > r.priority.priority && conflicts(other, r))
                    return false;
            }
            return true;
        }
    };
}
