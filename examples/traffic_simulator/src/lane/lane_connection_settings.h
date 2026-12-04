#pragma once

#include <cstdint>

namespace ts
{
    struct LaneConnectionSettings
    {
        bool operator==(const LaneConnectionSettings&) const = default;

        bool allowStraight   = true;
        bool allowLeftTurns  = true;
        bool allowRightTurns = true;
        bool allowUTurns     = false;

        bool validateJunctionContainment = true;

        float straightAngleThreshold = 30.0f;
        float uTurnAngleThreshold    = 150.0f;

        float handleScale   = 1.0f;
        float sampleSpacing = 0.25f;

        uint32_t minimumSamples = 16;
        uint32_t maximumSamples = 128;
    };
}
