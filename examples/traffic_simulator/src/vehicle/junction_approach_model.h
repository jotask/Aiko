#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace ts
{
    struct JunctionApproachParameters
    {
        float minimumRequestDistance = 10.0f;
        float maximumRequestDistance = 100.0f;
        float reactionTime = 1.0f;
        float maximumGrantLeadTime = 5.0f;
        float clearanceTimeMargin = 0.8f;
        float minimumRollingSpeed = 1.0f;
    };

    struct JunctionApproachInput
    {
        float distanceToEntry = 0.0f;
        float stopDistance = 0.0f;
        float speed = 0.0f;
        float desiredSpeed = 0.0f;
        float acceleration = 0.0f;
        float comfortableBraking = 0.0f;
    };

    struct JunctionClearanceInput
    {
        float remainingDistance = 0.0f;
        float speed = 0.0f;
        float crossingSpeed = 0.0f;
    };

    class JunctionApproachModel
    {
    public:
        static constexpr float Unknown = std::numeric_limits<float>::infinity();
        [[nodiscard]] static float requestDistance(const JunctionApproachInput&, const JunctionApproachParameters&);
        [[nodiscard]] static float arrivalTime(const JunctionApproachInput&);
        [[nodiscard]] static float clearanceTime(const JunctionClearanceInput&);
        [[nodiscard]] static float pacedSpeed(const JunctionApproachInput&, float secondsUntilClear, const JunctionApproachParameters&);
    };

    inline float JunctionApproachModel::requestDistance(
        const JunctionApproachInput& input, const JunctionApproachParameters& p)
    {
        if (!std::isfinite(input.speed) || input.speed < 0.0f ||
            !std::isfinite(input.comfortableBraking) || input.comfortableBraking <= 0.0f ||
            !std::isfinite(input.distanceToEntry) || !std::isfinite(input.stopDistance) ||
            !std::isfinite(p.reactionTime) || p.reactionTime < 0.0f ||
            !std::isfinite(p.minimumRequestDistance) || p.minimumRequestDistance < 0.0f ||
            !std::isfinite(p.maximumRequestDistance) ||
            p.maximumRequestDistance < p.minimumRequestDistance)
            return Unknown;

        const double speed = input.speed;
        const double reaction = speed * p.reactionTime;
        const double braking = speed * speed / (2.0 * input.comfortableBraking);
        const double offset = std::max(0.0, double(input.distanceToEntry) - input.stopDistance);
        return static_cast<float>(std::clamp(reaction + braking + offset,
            double(p.minimumRequestDistance), double(p.maximumRequestDistance)));
    }

    inline float JunctionApproachModel::arrivalTime(const JunctionApproachInput& input)
    {
        if (!std::isfinite(input.stopDistance)) return Unknown;
        if (input.stopDistance <= 0.0f) return 0.0f;
        if (!std::isfinite(input.speed) || input.speed < 0.0f ||
            !std::isfinite(input.desiredSpeed) || input.desiredSpeed <= 0.0f ||
            !std::isfinite(input.acceleration) || input.acceleration < 0.0f)
            return Unknown;

        const double distance = input.stopDistance;
        const double target = input.desiredSpeed;
        const double speed = std::min(double(input.speed), target);
        const double acceleration = input.acceleration;

        if (speed >= target || acceleration == 0.0)
            return speed > 0.0 ? static_cast<float>(distance / speed) : Unknown;

        const double accelerationTime = (target - speed) / acceleration;
        const double accelerationDistance = (speed + target) * 0.5 * accelerationTime;

        if (distance <= accelerationDistance)
        {
            // Stable form of the positive quadratic root.
            const double finalSpeed = std::sqrt(speed * speed + 2.0 * acceleration * distance);
            return static_cast<float>(2.0 * distance / (speed + finalSpeed));
        }

        return static_cast<float>(accelerationTime + (distance - accelerationDistance) / target);
    }

    inline float JunctionApproachModel::clearanceTime(const JunctionClearanceInput& input)
    {
        if (!std::isfinite(input.remainingDistance)) return Unknown;
        if (input.remainingDistance <= 0.0f) return 0.0f;
        if (!std::isfinite(input.speed) || !std::isfinite(input.crossingSpeed)) return Unknown;

        const float speed = std::min(input.speed, input.crossingSpeed);
        if (speed <= 0.0f) return Unknown;

        return input.remainingDistance / speed;
    }

    inline float JunctionApproachModel::pacedSpeed(
        const JunctionApproachInput& input, float secondsUntilClear,
        const JunctionApproachParameters& p)
    {
        constexpr float Fallback = -1.0f;
        if (!std::isfinite(secondsUntilClear) || secondsUntilClear < 0.0f ||
            !std::isfinite(input.stopDistance) || input.stopDistance <= 0.0f ||
            !std::isfinite(input.desiredSpeed) || input.desiredSpeed <= 0.0f ||
            !std::isfinite(p.clearanceTimeMargin) || p.clearanceTimeMargin < 0.0f ||
            !std::isfinite(p.minimumRollingSpeed) || p.minimumRollingSpeed < 0.0f)
            return Fallback;

        const double seconds = double(secondsUntilClear) + p.clearanceTimeMargin;
        const double speed = seconds > 0.0
            ? std::min(double(input.desiredSpeed), double(input.stopDistance) / seconds)
            : double(input.desiredSpeed);

        if (speed < p.minimumRollingSpeed) return Fallback;
        return static_cast<float>(speed);
    }
}
