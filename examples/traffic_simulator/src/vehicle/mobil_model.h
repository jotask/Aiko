#pragma once

#include <optional>

namespace ts
{
    struct MobilParameters
    {
        float politeness            = 0.3f;
        float accelerationThreshold = 0.2f; // m/s^2
        float safeBraking           = 4.0f; // positive magnitude, m/s^2
    };

    struct MobilAccelerationPair
    {
        float before = 0.0f;
        float after  = 0.0f;
    };

    struct MobilSituation
    {
        MobilAccelerationPair ego;
        std::optional<MobilAccelerationPair> oldFollower;
        std::optional<MobilAccelerationPair> newFollower;
    };

    struct MobilDecision
    {
        bool accepted   = false;
        float incentive = 0.0f;
    };

    class MobilModel
    {
    public:
        [[nodiscard]] static bool isSafe(const MobilSituation&, const MobilParameters&);
        [[nodiscard]] static float incentive(const MobilSituation&, const MobilParameters&);
        [[nodiscard]] static MobilDecision evaluate(const MobilSituation&, const MobilParameters&);
    };

    // TODO(student): implement these three bodies. These are deliberately
    // fail-closed placeholders, not the MOBIL algorithm.
    inline bool MobilModel::isSafe(const MobilSituation& situation, const MobilParameters& parameter)
    {
        if (situation.newFollower == std::nullopt)
        {
            return true;
        }
        return situation.newFollower.value().after > -parameter.safeBraking;
    }

    inline float MobilModel::incentive(const MobilSituation& situation, const MobilParameters& parameter)
    {
        const float egoDelta         = situation.ego.after - situation.ego.before;
        const float oldFollowerDelta = (situation.oldFollower.has_value()) ? situation.oldFollower.value().after - situation.oldFollower.value().before : 0.0f;
        const float newFollowerDelta = (situation.newFollower.has_value()) ? situation.newFollower.value().after - situation.newFollower.value().before : 0.0f;
        const float incentive        = egoDelta + parameter.politeness * (oldFollowerDelta + newFollowerDelta);
        return incentive;
    }

    inline MobilDecision MobilModel::evaluate(const MobilSituation& situation, const MobilParameters& parameter)
    {
        if (isSafe(situation, parameter) == false)
        {
            return {};
        }

        const float incentiveValue = incentive(situation, parameter);
        if (incentiveValue <= parameter.accelerationThreshold)
        {
            return {};
        }

        return {
                .accepted  = true,
                .incentive = incentiveValue,
        };
    }
}
