#pragma once

#include "road/road_types.h"

#include <cstdint>

namespace ts
{
    enum class LaneDirection : uint8_t
    {
        Forward,
        Backward
    };

    struct LaneId
    {
        SegmentId segmentId     = InvalidSegmentId;
        LaneDirection direction = LaneDirection::Forward;
        uint32_t index          = 0;

        bool operator==(const LaneId&) const = default;

        bool isValid() const
        {
            return segmentId != InvalidSegmentId;
        }
    };
}
