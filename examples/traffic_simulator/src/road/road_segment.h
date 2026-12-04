#pragma once

#include "road_curve.h"
#include "road_profile.h"
#include "road_types.h"

namespace ts
{
    struct RoadSegment
    {
        SegmentId id;
        NodeId startId;
        NodeId endId;
        RoadProfile profile;
        RoadCurve curve;
    };
}