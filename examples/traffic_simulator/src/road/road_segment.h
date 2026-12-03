#pragma once

#include "road_types.h"
#include "road_profile.h"

namespace ts
{
    struct RoadSegment
    {
        SegmentId id;
        NodeId startId;
        NodeId endId;
        RoadProfile profile;
    };
}