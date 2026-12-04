#pragma once

#include "math/math.h"
#include "road_types.h"

namespace ts
{
    struct RoadProfile
    {
        uint32_t forwardLaneCount  = 1;
        uint32_t backwardLaneCount = 1;
        float laneWidth            = 3.5f;
        float shoulderWidth        = 0.5f;
        float speedLimitKmh        = 50.0f;

        constexpr uint32_t laneCount() const
        {
            return forwardLaneCount + backwardLaneCount;
        }

        constexpr float totalWidth() const
        {
            return laneCount() * laneWidth + 2 * shoulderWidth;
        }

        bool isValid() const
        {
            if (!aiko::math::isfinite(speedLimitKmh) || speedLimitKmh < 5.0f || speedLimitKmh > 130.0f)
                return false;
            if (laneCount() == 0)
                return false;
            if (laneWidth <= 0.0f)
                return false;
            if (shoulderWidth < 0.0f)
                return false;
            if (aiko::math::isfinite(laneWidth) == false)
                return false;
            if (aiko::math::isfinite(shoulderWidth) == false)
                return false;
            if (aiko::math::isfinite(totalWidth()) == false)
                return false;
            return true;
        }
    };
}